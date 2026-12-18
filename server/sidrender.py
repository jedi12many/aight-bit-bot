"""Turn a .sid tune into SID register frames, for facey to play from the REU.

A .sid file is a 6502 program that drives the SID chip. Here it is run in a small
emulator (py65) and the 25 SID registers are written down once per frame, so the
C64 never runs the tune at all: it only copies each frame into the chip.

    render(data, seconds) -> (rate in hz, the chips, 25 bytes per chip for each frame)

Tunes that cannot be played this way raise Unsupported with the reason: RSID
files (they need the whole machine), tunes that wait for the raster, tunes that
put a SID at an address that cannot be one, and multi-speed tunes that run faster than the screen.
"""
import struct

from py65.devices.mpu6502 import MPU

REGS = 25                               # $d400-$d418
MAX_FRAMES = 20000                      # what facey has room for in the REU
INIT_LIMIT = 3_000_000                  # instructions: init may clear memory
PLAY_LIMIT = 300_000                    # one frame's worth of playing
PAL_CLOCK, NTSC_CLOCK = 985248, 1022727
RTI_STUBS = (0xEA31, 0xEA7E, 0xEA81, 0xFEBC)    # where the KERNAL would end an interrupt


class Unsupported(ValueError):
    """This tune cannot be played by frame."""


def parse(data: bytes) -> dict:
    if len(data) < 0x76 or data[:4] not in (b"PSID", b"RSID"):
        raise Unsupported("not a sid file")
    if data[:4] == b"RSID":
        raise Unsupported("RSID tunes need the full machine")
    version, offset, load, init, play, songs, start, speed = struct.unpack(">HHHHHHHI", data[4:22])
    flags = struct.unpack(">H", data[0x76:0x78])[0] if version >= 2 and len(data) >= 0x78 else 0
    # the first chip is at $d400; a version 3 file may name the address of a second and
    # a third as its high bits ($42 means $d420), and say which model each wants
    models = [flags >> 4 & 3, flags >> 6 & 3, flags >> 8 & 3]
    chips = [(0x40, models[0])]
    for n, at in enumerate((0x7A, 0x7B)):
        if version >= 3 and len(data) > at and data[at]:
            code = data[at]
            if code & 1 or not (0x42 <= code <= 0x7E or 0xE0 <= code <= 0xFE):
                raise Unsupported(f"it puts a SID chip at an address (${code:02x}) that cannot be used")
            if code in [c for c, _ in chips]:
                continue
            chips.append((code, models[n + 1] or models[0]))
    payload = data[offset:]
    if load == 0:
        if len(payload) < 2:
            raise Unsupported("the file is cut short")
        load = payload[0] | payload[1] << 8
        payload = payload[2:]
    if not payload or load + len(payload) > 0x10000:
        raise Unsupported("the tune does not fit in memory")
    return dict(load=load, init=init, play=play, songs=max(songs, 1), chips=chips,
                start=start or 1, speed=speed, ntsc=(flags >> 2) & 3 == 2,
                payload=payload)


class Player:
    def __init__(self, tune: dict, song: int):
        self.tune, self.song = tune, song
        self.cpu = MPU()
        mem = self.mem = self.cpu.memory
        mem[1] = 0x37
        mem[0x314], mem[0x315] = 0x31, 0xEA
        for address in RTI_STUBS:
            mem[address] = 0x40
        start = tune["load"]
        for i, byte in enumerate(tune["payload"]):
            mem[start + i] = byte
        end = start + len(tune["payload"])
        # somewhere to come back to that the tune does not occupy
        self.back = next(a for a in (0x0200, 0xFF00, 0x0334, 0x0800, 0xC000)
                         if not start <= a < end)

    def run(self, limit: int, what: str) -> None:
        cpu, back = self.cpu, self.back
        step = cpu.step
        for _ in range(limit):
            step()
            if cpu.pc == back:
                return
        raise Unsupported(f"{what} did not finish (a tune that waits for the raster?)")

    def call(self, address: int, limit: int) -> None:
        cpu = self.cpu
        cpu.sp = 0xFF
        cpu.stPushWord(self.back - 1)           # rts comes back here
        cpu.pc = address
        self.run(limit, "the tune")

    def interrupt(self, limit: int) -> None:
        cpu = self.cpu
        cpu.sp = 0xFF
        cpu.stPushWord(self.back)               # rti comes back here
        cpu.stPush(0x20)
        vector = 0x0314 if self.mem[1] & 3 == 3 else 0xFFFE
        cpu.pc = self.mem[vector] | self.mem[vector + 1] << 8
        self.run(limit, "the tune")

    def start(self) -> None:
        cpu = self.cpu
        cpu.a, cpu.x, cpu.y = self.song - 1, 0, 0
        self.call(self.tune["init"], INIT_LIMIT)

    def frame(self) -> bytes:
        if self.tune["play"]:
            self.call(self.tune["play"], PLAY_LIMIT)
        else:
            self.interrupt(PLAY_LIMIT)
        mem = self.mem
        return b"".join(bytes(mem[a:a + REGS]) for a in
                        (0xD000 + (code << 4) for code, _ in self.tune["chips"]))

    def rate(self) -> int:
        """Calls per second: the screen's, unless the tune uses a CIA timer."""
        tune, mem = self.tune, self.mem
        bit = min(self.song - 1, 31)
        if not tune["speed"] >> bit & 1:
            return 60 if tune["ntsc"] else 50
        latch = mem[0xDC04] | mem[0xDC05] << 8
        hz = (NTSC_CLOCK if tune["ntsc"] else PAL_CLOCK) / (latch + 1) if latch > 1 else 60
        if hz > 62:
            raise Unsupported(f"it plays {hz:.0f} times a second, faster than the screen")
        if hz < 49:
            raise Unsupported(f"it plays {hz:.0f} times a second")
        return 50 if hz < 55 else 60


def fade(frames: list, seconds: float, rate: int, chips: int = 1) -> None:
    """Bring the volume of every chip down over the last couple of seconds."""
    n = min(len(frames), int(seconds * rate))
    for i in range(n):
        f = bytearray(frames[len(frames) - n + i])
        for chip in range(chips):
            at = 24 + REGS * chip
            volume = f[at] & 15
            f[at] = (f[at] & 0xF0) | (volume * (n - 1 - i) // n)
        frames[len(frames) - n + i] = bytes(f)


def render(data: bytes, seconds: float = 180, song: int = 0) -> tuple[int, list, bytes]:
    """The rate, the chips as (address code, model) and, for each frame, the 25 registers
    of every chip one after the other."""
    tune = parse(data)
    song = song or tune["start"]
    if not 1 <= song <= tune["songs"]:
        song = 1
    player = Player(tune, song)
    player.start()
    rate = player.rate()
    chips = tune["chips"]
    count = min(int(seconds * rate), MAX_FRAMES, 2_000_000 // (REGS * len(chips)))
    frames = [player.frame() for _ in range(count)]
    fade(frames, 2.0, rate, len(chips))
    return rate, chips, b"".join(frames)
