#!/usr/bin/env python3
"""Speak a line with Piper and crunch it to 8-bit mono for the C64.

usage: say.py MODEL.onnx "text to say" [out.wav] [rate]
"""
import subprocess
import sys
import tempfile
from pathlib import Path


def main() -> None:
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    model, text = sys.argv[1], sys.argv[2]
    out = sys.argv[3] if len(sys.argv) > 3 else "hello.wav"
    rate = sys.argv[4] if len(sys.argv) > 4 else "8000"

    with tempfile.TemporaryDirectory() as tmp:
        clean = str(Path(tmp) / "clean.wav")
        subprocess.run(["piper", "--model", model, "--output_file", clean],
                       input=text.encode(), check=True)
        subprocess.run(["ffmpeg", "-v", "error", "-y", "-i", clean,
                        "-ar", rate, "-ac", "1", "-c:a", "pcm_u8", out],
                       check=True)


if __name__ == "__main__":
    main()
