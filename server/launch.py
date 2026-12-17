#!/usr/bin/env python3
"""Put face.prg on the Ultimate and start it, over the LAN.

usage: launch.py [facey64|facey77]

Needs C64U_IP (config or environment). The password, if the Ultimate has one, is
read from C64U_PASSWORD or ~/c64.pwd. This machine's address is written into the
program first, so nothing has to be typed on the C64.
"""
import ftplib
import io
import os
import socket
import sys
import urllib.request
from pathlib import Path

import config  # noqa: F401  (loads settings)

PRG = Path(__file__).resolve().parent.parent / "dist" / "face.prg"
MARKER = bytes([0xde, 0x64, 0xc0, 0x9f])
REMOTE = "/SD/facey64/face.prg"


def patch(prg: bytes, address: str, style: str = "") -> bytes:
    """Fill in the server address and look that face.c leaves room for."""
    at = prg.find(MARKER)
    if at < 0 or len(address) > 15:
        raise RuntimeError("face.prg has no room for the server address")
    at += len(MARKER)
    look = bytes([7 if "77" in style else 4])
    return (prg[:at] + address.encode("ascii").ljust(16, b"\0") + look
            + prg[at + 17:])


def password() -> str:
    if value := os.environ.get("C64U_PASSWORD"):
        return value
    path = Path.home() / "c64.pwd"
    return path.read_text(encoding="utf-8-sig").strip() if path.is_file() else ""


def own_address(c64: str) -> str:
    """The address the C64 can reach us on (nothing is actually sent)."""
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
        s.connect((c64, 80))
        return s.getsockname()[0]


def launch() -> None:
    c64 = os.environ.get("C64U_IP")
    if not c64:
        raise RuntimeError("C64U_IP is not set (see `bot config`)")
    prg = patch(PRG.read_bytes(), own_address(c64),
                os.environ.get("STYLE", ""))
    secret = password()
    try:
        with ftplib.FTP(c64, timeout=10) as ftp:
            ftp.login("anonymous", secret)
            try:
                ftp.mkd("/SD/facey64")
            except ftplib.error_perm:
                pass                        # already there
            ftp.storbinary(f"STOR {REMOTE}", io.BytesIO(prg))
    except (OSError, ftplib.Error) as e:
        raise RuntimeError(f"ftp upload to {c64}: {e} (is the FTP file service "
                           "on, and the address right?)") from e
    request = urllib.request.Request(
        f"http://{c64}/v1/runners:run_prg?file={REMOTE}", method="PUT",
        headers={"X-Password": secret} if secret else {})
    try:
        urllib.request.urlopen(request, timeout=10).close()
    except OSError as e:
        raise RuntimeError(f"uploaded, but could not run it on {c64}: {e} (is "
                           "the web remote control service on?)") from e
    print(f"started face.prg on {c64}")


if __name__ == "__main__":
    if len(sys.argv) > 1:
        os.environ["STYLE"] = sys.argv[1]
    try:
        launch()
    except (RuntimeError, OSError, ftplib.Error) as e:
        sys.exit(f"could not start the c64: {e}")
