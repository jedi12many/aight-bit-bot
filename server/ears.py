"""Record from the mic and turn it into text, all on this machine.

MIC picks the ALSA device (see `arecord -L`), WHISPER_MODEL the model.
"""
import os
import signal
import subprocess
import tempfile
from pathlib import Path

MIC = os.environ.get("MIC", "plughw:CARD=SoloCast")
MODEL = os.environ.get("WHISPER_MODEL", "base.en")
MAX_SECONDS = 30


class Ears:
    def __init__(self):
        from faster_whisper import WhisperModel  # optional dependency
        self.model = WhisperModel(MODEL, device="cpu", compute_type="int8")
        self.tmp = tempfile.TemporaryDirectory()
        self.wav = str(Path(self.tmp.name) / "heard.wav")
        self.recorder = None

    def start(self) -> None:
        self.cancel()
        Path(self.wav).unlink(missing_ok=True)
        self.recorder = subprocess.Popen(
            ["arecord", "-q", "-D", MIC, "-f", "S16_LE", "-r", "16000",
             "-c", "1", "-d", str(MAX_SECONDS), self.wav])

    def cancel(self) -> None:
        if self.recorder:
            # SIGINT lets arecord finish the wav header
            self.recorder.send_signal(signal.SIGINT)
            self.recorder.wait(timeout=5)
            self.recorder = None

    def stop(self) -> str:
        """Stop recording and return what was said ("" if nothing)."""
        if not self.recorder:
            return ""
        self.cancel()
        if not Path(self.wav).is_file():
            raise RuntimeError(f"no recording; is MIC={MIC} right?")
        segments, _ = self.model.transcribe(self.wav, language="en",
                                            vad_filter=True)
        return " ".join(s.text.strip() for s in segments).strip()
