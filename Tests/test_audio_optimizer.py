#!/usr/bin/env python3
"""End-to-end tests for audio optimization with FFmpeg and libvorbis."""
import hashlib
import math
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest
import wave
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
TOOL = ROOT / "Tools/optimize_audio.py"
FFMPEG = shutil.which("ffmpeg")


def make_wave(path):
    with wave.open(str(path), "wb") as sound:
        sound.setnchannels(1)
        sound.setsampwidth(2)
        sound.setframerate(22050)
        sound.writeframes(b"".join(struct.pack("<h", int(10000 * math.sin(i * 0.1))) for i in range(22050)))


@unittest.skipUnless(FFMPEG, "FFmpeg is not installed")
class AudioOptimizerTests(unittest.TestCase):
    def test_ogg_output_decodes_and_does_not_overwrite_source(self):
        with tempfile.TemporaryDirectory() as tmp:
            source = Path(tmp) / "source"
            source.mkdir()
            path = source / "tone.wav"
            make_wave(path)
            before = hashlib.sha256(path.read_bytes()).digest()
            output = source / "mobile"
            args = [sys.executable, str(TOOL), str(source), "--output", str(output)]
            result = subprocess.run(args, capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stderr)
            ogg = output / "tone.ogg"
            self.assertEqual(ogg.read_bytes()[:4], b"OggS")
            subprocess.run([FFMPEG, "-nostdin", "-v", "error", "-i", str(ogg), "-f", "null", "-"],
                           check=True, capture_output=True)
            self.assertEqual(hashlib.sha256(path.read_bytes()).digest(), before)
            refused = subprocess.run(args, capture_output=True, text=True)
            self.assertEqual(refused.returncode, 2)
            result = subprocess.run(args + ["--force"], capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertIn("Optimized 1 audio file(s)", result.stdout)
            self.assertFalse((output / "mobile").exists())
            self.assertEqual(hashlib.sha256(path.read_bytes()).digest(), before)

    def test_output_name_collision_is_rejected(self):
        with tempfile.TemporaryDirectory() as tmp:
            source = Path(tmp) / "source"
            source.mkdir()
            make_wave(source / "same.wav")
            (source / "same.mp3").write_bytes(b"not needed")
            result = subprocess.run([sys.executable, str(TOOL), str(source), "--output", str(Path(tmp) / "out")],
                                    capture_output=True, text=True)
            self.assertEqual(result.returncode, 2)
            self.assertIn("same output path", result.stderr)
            self.assertFalse((Path(tmp) / "out").exists())


if __name__ == "__main__":
    unittest.main()
