"""Private stdin/stdout helper launched by Voyager. No recording, network or files per turn."""
import os
import re
import struct
import sys
from pathlib import Path
from functools import lru_cache

os.environ["OMP_NUM_THREADS"] = "2"
os.environ["OPENBLAS_NUM_THREADS"] = "1"
import numpy as np
import sherpa_onnx as so

ROOT = Path(__file__).resolve().parent
TTS = ROOT / "kitten-nano-en-v0_8-int8"
ASR = ROOT / "sherpa-onnx-nemo-parakeet_tdt_ctc_110m-en-36000-int8"


def load_voice():
    voice = so.OfflineTtsKittenModelConfig(
        model=str(TTS / "model.int8.onnx"), voices=str(TTS / "voices.bin"),
        tokens=str(TTS / "tokens.txt"), data_dir=str(TTS / "espeak-ng-data"))
    return so.OfflineTts(so.OfflineTtsConfig(model=so.OfflineTtsModelConfig(
        kitten=voice, num_threads=2, provider="cpu")))


def load_ear():
    return so.OfflineRecognizer.from_nemo_ctc(model=str(ASR / "model.int8.onnx"),
        tokens=str(ASR / "tokens.txt"), num_threads=2, provider="cpu")


def recognize(ear, pcm):
    signal = np.frombuffer(pcm, dtype="<i2").astype(np.float32) / 32768
    if np.count_nonzero(np.abs(signal) > .003) < 160:
        return ""
    stream = ear.create_stream()
    stream.accept_waveform(16000, np.pad(signal, (1600, 4800)))
    ear.decode_stream(stream)
    text = " ".join(stream.result.text.split())
    return text if 0 < len(text) <= 160 else ""


# Cache only NPC lines, never input audio or player transcripts. At most
# eight complete 19-second mono utterances (under 7 MiB).
@lru_cache(maxsize=8)
def speak(voice, text, speaker, rate):
    text = re.sub(r"\[([A-Z])\]", r"the \1 key", text).replace(" / ", ", ").replace("&", "and")
    audio = voice.generate(text, sid=speaker, speed=rate / 100)
    if audio.sample_rate != 24000 or not 1200 <= len(audio.samples) <= 24000 * 19:
        return b""
    data = np.asarray(audio.samples, dtype=np.float32)
    peak = np.max(np.abs(data))
    if not np.isfinite(peak) or peak < .01:
        return b""
    return (data * (28300.0 / peak)).astype("<i2").tobytes()


def run():
    # Binary protocol. One request at a time, no shell or path arguments.
    # Header = operation, speaker, speed percent, byte count. A zero reply
    # means no result. Drop references to input bytes after each transaction.
    pipe, output = sys.stdin.buffer, sys.stdout.buffer
    voice = load_voice()
    ear = None
    output.write(b"VOY1")
    output.flush()
    while header := pipe.read(16):
        if len(header) != 16:
            return
        op, speaker, rate, size = struct.unpack("<4I", header)
        if op not in (1, 2) or not 0 < size <= (2048 if op == 1 else 256000):
            return
        data = pipe.read(size)
        if len(data) != size:
            return
        try:
            if op == 1 and speaker < 8 and 90 <= rate <= 115:
                result = speak(voice, data.decode("utf-8"), speaker, rate)
            elif op == 2 and size % 2 == 0:
                if ear is None:
                    ear = load_ear()
                result = recognize(ear, data).encode("utf-8")
            else:
                return
        except (RuntimeError, ValueError, TypeError):
            result = b""
        del data
        output.write(struct.pack("<I", len(result)))
        output.write(result)
        output.flush()
        del result
        if op == 1 and ear is None:
            # Load during the first spoken greeting, after handing off its audio.
            ear = load_ear()


if __name__ == "__main__":
    run()
