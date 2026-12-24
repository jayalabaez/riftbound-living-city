"""Exercise the installed Windows voice worker without a microphone or game.

Run py -3.12 Scripts/test_voyager_voice.py after installing Voyager voice.
Both subprocesses use the same framed pipes and isolated runtime as the game.
"""
from array import array
from io import BytesIO
import os
from pathlib import Path
import re
import struct
import subprocess
import unittest

ROOT = Path(os.environ["LOCALAPPDATA"]) / "Riftbound" / "Voice-en-v1"
PYTHON = ROOT / "runtime" / "Scripts" / "python.exe"
LINE = b"I live near the market. Where are you headed?"


def request(op, payload, speaker=0, speed=0):
    return struct.pack("<4I", op, speaker, speed, len(payload)) + payload


def exchange(*messages, invalid_tail=b''):
    result = subprocess.run([str(PYTHON), "-I", "-B", "voice.py"], cwd=ROOT,
                            input=b"".join(messages) + invalid_tail, capture_output=True,
                            check=True, timeout=90)
    stream = BytesIO(result.stdout)
    if stream.read(4) != b"VOY1":
        raise ValueError("Missing worker handshake")
    replies = []
    for _ in messages:
        size, = struct.unpack("<I", stream.read(4))
        data = stream.read(size)
        if len(data) != size:
            raise ValueError("Truncated reply")
        replies.append(data)
    if stream.read(1):
        raise ValueError("Trailing bytes after final reply")
    return replies


def downsample(pcm):
    # Convert the 24 kHz synthesized sentence to the 16 kHz input rate.
    samples = array("h", pcm)
    output = array("h")
    for i in range(0, len(samples) - 2, 3):
        output.append(samples[i])
        output.append((samples[i + 1] + samples[i + 2]) // 2)
    return output.tobytes()


class VoiceTest(unittest.TestCase):
    def test_installed_worker(self):
        source = Path(__file__).with_name("voyager_voice.py")
        self.assertEqual(source.read_text(), (ROOT / "voice.py").read_text(),
                         "Rerun Scripts/Install-VoyagerVoice.ps1")

    def test_round_trip(self):
        prompts = [request(1, LINE, i, 107) for i in range(8)]
        # An invalid speaker ends the session without writing a response.
        *voices, replay, silence = exchange(
            *prompts, prompts[0], request(2, bytes(256000)),
            invalid_tail=request(1, LINE, 8, 107) + prompts[0])
        self.assertEqual(voices[0], replay)
        self.assertEqual(silence, b"")
        self.assertEqual(len(set(voices)), 8)
        for i, pcm in enumerate(voices):
            self.assertTrue(48000 <= len(pcm) <= 8 * 48000 and len(pcm) % 2 == 0, i)
        replies = exchange(*(request(2, downsample(pcm)) for pcm in voices))
        for i, text in enumerate(replies):
            with self.subTest(speaker=i):
                self.assertEqual(re.findall(rb"[a-z]+", text.lower()),
                                 re.findall(rb"[a-z]+", LINE.lower()))


if __name__ == "__main__":
    unittest.main(verbosity=2)
