"""Original music: the character asks for a piece, a second request to Claude writes
it as a short score, and this turns the score into SID register frames, the same
frames that facey plays for any other tune. Scores are kept in
~/.facey64/compositions/ so they can be played again (and favourited).

The score format is plain text (see SYSTEM below). Everything here is plain Python:
no emulator is involved, the registers are made directly.
"""
import hashlib
import json
import math
import os
import re
import struct
import time
import urllib.request

from config import HOME

FOLDER = HOME / "compositions"
PREFIX = "COMPOSED/"
URL = "https://api.anthropic.com/v1/messages"
CLOCK = 985248                          # a PAL machine: the Ultimate's SID follows its setting
FPS = 50
MIN_SECONDS, MAX_SECONDS = 8, 150
BRIEFS: dict = {}                       # path -> what was asked for, while it is written

WAVES = {"tri": 0x10, "saw": 0x20, "pulse": 0x40, "noise": 0x80}
NOTES = {"C": 0, "D": 2, "E": 4, "F": 5, "G": 7, "A": 9, "B": 11}
DRUMS = "KSH"
TOKEN = re.compile(r"^([A-Ga-g][#b]?[0-8]|[RrKSHksh]):(\d{1,2})$")

SYSTEM = """You are a composer for the Commodore 64's SID sound chip: three voices, each
with one waveform at a time. Write one short original piece for the request you are
given. Reply with the score only, in exactly this format, with no commentary and no
markdown:

TITLE: a short title
TEMPO: beats per minute, 70 to 170
VOICE 1: wave=pulse pw=0.4 adsr=0,8,6,3 vib=1 gate=0.85
notes for voice 1
VOICE 2: wave=saw adsr=0,6,4,2 gate=0.7
notes for voice 2
VOICE 3: wave=tri adsr=0,9,9,2 gate=0.9
notes for voice 3 (bass, with drum hits)
END

Notes: NAME:LENGTH, where NAME is a note such as C4, F#3 or Bb2 (C4 is middle C; use
octaves 1 to 7), or R for a rest, and LENGTH counts sixteenth notes: 1 is a sixteenth,
2 an eighth, 4 a quarter, 8 a half, 16 a whole note (a bar of 4/4). Drums are K (kick),
S (snare) and H (hi-hat) with a length, used in place of a note in any voice (a voice
plays one thing at a time, so a bass voice can alternate bass notes and drum hits).
Separate notes by spaces; write | between bars if you like. Repeat a pattern with
[ ... ]x4. Each voice may span several lines.

Voice settings: wave is tri, saw, pulse or noise (pulse+saw is allowed); pw is the pulse
width, 0.1 to 0.9 (0.5 is a square wave; pulse only); pwm=1 sweeps the pulse width;
vib=1 adds vibrato on held notes; gate is the fraction of each note that is held before
release, 0.5 to 1; adsr is attack, decay, sustain, release, each a number from 0 to 15
(attack 0 is instant; sustain 15 is full volume; long release rings on).

Guidance: write real music, not a scale. Pick a key and keep to it. Voice 1 carries a
memorable melody in the range C4 to C6, repeated with variations. Voice 2 supplies
harmony: arpeggiated chords in sixteenths (a chord as C3 E3 G3 E3 ...) or counter
melody in C3 to C5. Voice 3 is the bass in C1 to C3 with drum hits for the beat. Give the
piece a shape: a short intro, a main theme, a contrasting section, the theme again, and
an ending that settles on the home note. Aim for 40 to 90 seconds in all (at 120 bpm a
bar of 16 sixteenths lasts 2 seconds, so 20 to 45 bars); make every voice the same
total length. Match the mood and style that was asked for.

Example of a little piece (yours should be longer and richer):

TITLE: Tiny Sunrise
TEMPO: 100
VOICE 1: wave=pulse pw=0.5 adsr=0,8,6,4 vib=1 gate=0.85
R:16 | [E5:4 G5:4 A5:8 | G5:4 E5:4 D5:8]x2 | C5:16
VOICE 2: wave=saw adsr=0,6,3,2 gate=0.6
[C3:2 E3:2 G3:2 E3:2]x8 | [A2:2 C3:2 E3:2 C3:2]x4 | C3:16
VOICE 3: wave=tri adsr=0,9,9,2 gate=0.9
[C2:4 K:2 C2:2 G2:4 S:2 G2:2]x4 | C2:16
END
"""


# ---- the score ----

def _words(text: str) -> list:
    return re.sub(r"([\[\]])", r" \1 ", text.replace("|", " ").replace(",", " ")).split()


def _sequence(words: list, at: int = 0, nested: bool = False):
    """Notes from words[at:]: [(kind, midi, sixteenths)] and where it stopped."""
    out: list = []
    while at < len(words):
        word = words[at]
        if word == "[":
            inner, at = _sequence(words, at + 1, True)
            times = 1
            if at < len(words) and re.fullmatch(r"[x*]\d{1,2}", words[at], re.I):
                times = int(words[at][1:])
                at += 1
            out += inner * max(1, min(times, 64))
            continue
        if word == "]":
            if not nested:
                raise ValueError("a ] without its [")
            return out, at + 1
        match = TOKEN.match(word)
        if not match:
            raise ValueError(f"cannot read the note {word!r}")
        name, length = match[1], int(match[2])
        if not 1 <= length <= 32:
            raise ValueError(f"the length in {word!r} must be 1 to 32")
        if name.upper() in ("R",) + tuple(DRUMS):
            out.append((name.upper(), 0, length))
        else:
            midi = 12 * (int(name[-1]) + 1) + NOTES[name[0].upper()]
            if name[1:-1] == "#":
                midi += 1
            elif name[1:-1] == "b":
                midi -= 1
            out.append(("N", midi, length))
        at += 1
    if nested:
        raise ValueError("a [ without its ]")
    return out, at


def parse(text: str) -> dict:
    """The score as {title, tempo, voices: [{wave, pw, ad, sr, vib, pwm, gate, events}]}."""
    text = re.sub(r"```\w*", "", text)
    title, tempo, voices, current = "", 120, [], None
    for line in text.splitlines():
        line = line.strip().strip("*").strip()
        upper = line.upper()
        if upper.startswith("TITLE:"):
            title = line[6:].strip()[:60]
        elif upper.startswith("TEMPO:"):
            digits = re.search(r"\d+", line)
            tempo = max(60, min(int(digits[0]) if digits else 120, 200))
        elif upper.startswith("VOICE"):
            head, _, settings = line.partition(":")
            current = {"wave": 0x40, "pw": 0.5, "ad": 0x08, "sr": 0xa4, "vib": 0,
                       "pwm": 0, "gate": 0.85, "text": ""}
            voices.append(current)
            for item in settings.split():
                key, _, value = item.partition("=")
                key = key.lower()
                if key == "wave":
                    bits = 0
                    for w in re.split(r"[+,/]", value.lower()):
                        if w not in WAVES:
                            raise ValueError(f"unknown wave {w!r}")
                        bits |= WAVES[w]
                    current["wave"] = bits
                elif key == "pw":
                    current["pw"] = max(0.05, min(float(value), 0.95))
                elif key == "adsr":
                    a, d, s, r = (max(0, min(int(x), 15)) for x in value.split(","))
                    current["ad"], current["sr"] = a << 4 | d, s << 4 | r
                elif key in ("vib", "pwm"):
                    current[key] = 1 if value not in ("0", "", "off") else 0
                elif key == "gate":
                    current["gate"] = max(0.3, min(float(value), 1.0))
        elif upper.startswith("END"):
            break
        elif current is not None and line:
            current["text"] += " " + line
    if not 1 <= len(voices) <= 3:
        raise ValueError("a score needs one to three VOICE lines")
    for v in voices:
        v["events"], _ = _sequence(_words(v.pop("text")))
    return {"title": title or "Untitled", "tempo": tempo, "voices": voices}


# ---- the registers ----

def _freq(midi: float) -> int:
    return min(65535, round(440 * 2 ** ((midi - 69) / 12) * 16777216 / CLOCK))


def _voice_frame(voice: dict, kind: str, midi: int, i: int, n: int, f: int, last: int):
    """The seven registers of one voice for frame i of an event n frames long (the
    frequency it ends on is returned too, for the rests that follow)."""
    pw, ad, sr = voice["pw"], voice["ad"], voice["sr"]
    if kind == "N":
        on = max(1, round(n * voice["gate"]))
        cents = 0.3 * math.sin(2 * math.pi * 5.5 * i / FPS) if voice["vib"] and i > 6 else 0
        last = _freq(midi + cents)
        ctrl = voice["wave"] | (1 if i < on else 0)
        if voice["pwm"]:
            pw = 0.5 + 0.35 * math.sin(2 * math.pi * 0.7 * f / FPS)
    elif kind == "R":
        ctrl = voice["wave"]
    else:                                           # a drum has its own sound
        pw, ad, sr = 0.5, 0x04, 0x00
        if kind == "K":
            ctrl = 0x10 | (1 if i < 6 else 0)
            last = max(0x0180, round(0x1c00 * 0.55 ** i))
        elif kind == "S":
            ctrl = 0x80 | (1 if i < 4 else 0)
            last, ad = 0x3a00, 0x05
        else:
            ctrl = 0x80 | (1 if i < 2 else 0)
            last, ad = 0xa000, 0x02
    return struct.pack("<HHBBB", last, round(pw * 4095), ctrl, ad, sr), last


def render(score: dict) -> bytes:
    """"AM", the number of frames (2), the rate (1), then 25 registers a frame."""
    per_16th = 750 / score["tempo"]                 # frames in a sixteenth note
    spans = []
    for voice in score["voices"]:
        at, marks = 0.0, []
        for kind, midi, length in voice["events"]:
            marks.append((kind, midi, round(at), round(at + length * per_16th)))
            at += length * per_16th
        spans.append(marks)
    frames = max((m[-1][3] for m in spans if m), default=0)
    if frames < MIN_SECONDS * FPS:
        raise ValueError(f"the piece is only {frames / FPS:.0f} seconds long")
    frames = min(frames, MAX_SECONDS * FPS) + 20    # a moment for the last note to die
    regs = [bytearray(25) for _ in range(frames)]
    for frame in regs:
        frame[24] = 0x0f                            # full volume, no filter
    for number, (voice, marks) in enumerate(zip(score["voices"], spans)):
        base, last, end = 7 * number, 0, 0
        for kind, midi, a, b in marks:
            for f in range(a, min(b, frames)):
                packed, last = _voice_frame(voice, kind, midi, f - a, b - a, f, last)
                regs[f][base:base + 7] = packed
            end = max(end, min(b, frames))
        for f in range(end, frames):                # silence: the voice keeps its settings
            regs[f][base:base + 7] = struct.pack(
                "<HHBBB", last, round(voice["pw"] * 4095), voice["wave"], voice["ad"],
                voice["sr"])
    return b"AM" + struct.pack("<HB", frames, FPS) + b"".join(bytes(r) for r in regs)


# ---- asking for it, keeping it ----

def reserve(brief: str) -> str:
    """The path a piece will have once it is written."""
    slug = re.sub(r"[^a-z0-9]+", "-", brief.lower()).strip("-")[:32].strip("-") or "piece"
    path = f"{PREFIX}{slug}-{hashlib.sha1((brief + str(time.time())).encode()).hexdigest()[:4]}.txt"
    BRIEFS[path] = brief
    return path


def is_composed(path: str) -> bool:
    return path.startswith(PREFIX)


def _file(path: str):
    return FOLDER / path.removeprefix(PREFIX).replace("/", "_")


def saved() -> list:
    """The pieces kept so far."""
    try:
        return sorted(PREFIX + f.name for f in FOLDER.glob("*.txt"))
    except OSError:
        return []


def title(path: str) -> str:
    try:
        for line in _file(path).read_text(encoding="utf-8").splitlines():
            if line.upper().startswith("TITLE:"):
                return f"{line[6:].strip()} (original)"
    except OSError:
        pass
    return BRIEFS.get(path, "an original piece")[:40] + " (original)"


def write(brief: str, key: str) -> str:
    """Ask Claude for a score."""
    body = {"model": os.environ.get("COMPOSE_MODEL", "claude-sonnet-5-5"),
            "max_tokens": 6000, "system": SYSTEM,
            "messages": [{"role": "user", "content": brief}]}
    request = urllib.request.Request(
        URL, data=json.dumps(body).encode(),
        headers={"x-api-key": key, "anthropic-version": "2023-06-01",
                 "content-type": "application/json"})
    with urllib.request.urlopen(request, timeout=180) as reply:
        data = json.loads(reply.read())
    return "".join(b.get("text", "") for b in data.get("content", []))


def make(path: str, key: str | None = None) -> bytes:
    """The message for a piece: from its saved score, or written now from the brief."""
    saved_as = _file(path)
    if saved_as.is_file():
        return render(parse(saved_as.read_text(encoding="utf-8")))
    brief = BRIEFS.get(path)
    if not brief:
        raise RuntimeError("that piece is not there any more")
    if not key:
        import brain
        key = brain.load_key()
    if not key:
        raise RuntimeError("no api key to compose with")
    problem = ""
    for attempt in range(2):
        text = write(brief if not problem else
                     f"{brief}\n\nYour last score could not be used ({problem}). "
                     "Write it again, following the format exactly.", key)
        try:
            data = render(parse(text))
            break
        except (ValueError, KeyError, IndexError) as e:
            problem = str(e)
            print(f"composing: {problem}")
    else:
        raise RuntimeError(f"could not write a usable piece ({problem})")
    FOLDER.mkdir(mode=0o700, parents=True, exist_ok=True)
    saved_as.write_text(re.sub(r"```\w*", "", text).strip() + "\n", encoding="utf-8")
    BRIEFS.pop(path, None)
    return data
