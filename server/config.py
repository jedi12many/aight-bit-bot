"""Settings from ~/.facey64/config, one NAME=value a line.

Anything already set in the environment wins. NAME_PERSONA (PITCH_MONTY)
overrides NAME for that character only. Import this before the other modules.
"""
import os
from pathlib import Path

HOME = Path.home() / ".facey64"
FILE = HOME / "config"


def load(path: Path = FILE) -> None:
    try:
        text = path.read_text(encoding="utf-8-sig")
    except OSError:
        return
    for line in text.splitlines():
        line = line.strip()
        if "=" in line and not line.startswith("#"):
            name, value = line.split("=", 1)
            if value := value.strip().strip("\"'"):
                os.environ.setdefault(name.strip(), os.path.expandvars(value))


def setting(name: str, persona: str, default: str = "") -> str:
    return (os.environ.get(f"{name}_{persona.upper()}")
            or os.environ.get(name) or default)


load()
