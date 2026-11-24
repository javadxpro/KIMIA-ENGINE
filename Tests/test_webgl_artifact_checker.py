#!/usr/bin/env python3
"""Unit tests for the WebGL artifact packaging checker; no SDK/browser needed."""
from __future__ import annotations

import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
CHECKER = ROOT / "Tools" / "check_webgl_artifacts.py"


class WebGLArtifactCheckerTests(unittest.TestCase):
    def make_fixture(self, directory: Path, target: str) -> None:
        (directory / f"{target}.html").write_text(
            f'<script src="{target}.js"></script>'
            '<script src="qrcode-generator.js"></script>'
            '<script src="webrtc-peer.js"></script>'
            '<script src="touch-stick.js"></script>'
            '<script src="game-audio.js"></script>',
            encoding="utf-8",
        )
        (directory / f"{target}.js").write_text(
            f'var wasm="{target}.wasm", data="{target}.data";',
            encoding="utf-8",
        )
        for suffix in (".wasm", ".data"):
            (directory / f"{target}{suffix}").write_bytes(b"fixture")
        for name in ("qrcode-generator.js", "webrtc-peer.js", "touch-stick.js", "game-audio.js"):
            (directory / name).write_text("// fixture", encoding="utf-8")

    def run_checker(self, directory: Path, target: str = "all") -> subprocess.CompletedProcess[str]:
        return subprocess.run(
            [sys.executable, str(CHECKER), "--build-dir", str(directory), "--target", target],
            check=False,
            capture_output=True,
            text=True,
        )

    def test_accepts_complete_artifact_fixture(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            directory = Path(temporary)
            self.make_fixture(directory, "kimia_webgl")
            self.make_fixture(directory, "kimia_street_demo")
            result = self.run_checker(directory)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertIn("packaging only", result.stdout)

    def test_rejects_missing_audio_bridge(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            directory = Path(temporary)
            self.make_fixture(directory, "kimia_webgl")
            (directory / "game-audio.js").unlink()
            result = self.run_checker(directory, "webgl")
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("missing or empty: game-audio.js", result.stderr)

    def test_rejects_missing_artifacts(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            result = self.run_checker(Path(temporary), "webgl")
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("missing: kimia_webgl.wasm", result.stderr)


if __name__ == "__main__":
    unittest.main()
