#!/usr/bin/env python3
"""Integration tests for the safe, source-preserving image optimizer."""
from __future__ import annotations

import hashlib
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
OPTIMIZER = ROOT / "Tools" / "optimize_assets.py"
MAGICK = shutil.which("magick")
CONVERT = shutil.which("convert")
IDENTIFY = shutil.which("identify")
HAS_IMAGEMAGICK = bool(MAGICK or (CONVERT and IDENTIFY))


def image_command() -> list[str]:
    return [MAGICK, "convert"] if MAGICK else [CONVERT]


@unittest.skipUnless(HAS_IMAGEMAGICK, "ImageMagick is not installed")
class AssetOptimizerTests(unittest.TestCase):
    def test_downscales_without_modifying_sources_and_refuses_overwrite(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            source_root = root / "source"
            output_root = root / "optimized"
            source_root.mkdir()
            source = source_root / "texture.png"
            subprocess.run(
                [*image_command(), "-size", "1800x900", "gradient:#292929-#b0b0b0", str(source)],
                check=True,
                capture_output=True,
            )
            original_hash = hashlib.sha256(source.read_bytes()).hexdigest()
            original_bytes = source.stat().st_size

            result = subprocess.run(
                [
                    sys.executable, str(OPTIMIZER), str(source_root), "--output", str(output_root),
                    "--max-dimension", "1024",
                ],
                capture_output=True,
                text=True,
                check=False,
            )
            self.assertEqual(result.returncode, 0, result.stderr)
            optimized = output_root / "texture.png"
            identify_command = [MAGICK, "identify"] if MAGICK else [IDENTIFY]
            dimensions = subprocess.run(
                [*identify_command, "-format", "%w %h", str(optimized)],
                capture_output=True,
                text=True,
                check=True,
            ).stdout.split()
            self.assertEqual(dimensions, ["1024", "512"])
            self.assertLess(optimized.stat().st_size, original_bytes)
            self.assertEqual(hashlib.sha256(source.read_bytes()).hexdigest(), original_hash)

            refused = subprocess.run(
                [
                    sys.executable, str(OPTIMIZER), str(source_root), "--output", str(output_root),
                    "--max-dimension", "1024",
                ],
                capture_output=True,
                text=True,
                check=False,
            )
            self.assertEqual(refused.returncode, 2)
            self.assertIn("refusing to overwrite", refused.stderr)
            self.assertEqual(hashlib.sha256(source.read_bytes()).hexdigest(), original_hash)


    def test_nested_destination_and_symlink_safety(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            source = root / "source"
            source.mkdir()
            image = source / "texture.png"
            subprocess.run([*image_command(), "-size", "12x8", "xc:red", str(image)],
                           check=True, capture_output=True)
            before = image.read_bytes()
            output = source / "mobile"
            args = [sys.executable, str(OPTIMIZER), str(source), "--output", str(output), "--force"]
            for _ in range(2):
                result = subprocess.run(args, capture_output=True, text=True)
                self.assertEqual(result.returncode, 0, result.stderr)
                self.assertIn("Optimized 1 texture(s)", result.stdout)
                self.assertFalse((output / "mobile").exists())
            self.assertEqual(image.read_bytes(), before)
            (output / "texture.png").unlink()
            try:
                (output / "texture.png").symlink_to(image)
            except (OSError, NotImplementedError):
                self.skipTest("symlinks unavailable")
            result = subprocess.run(args, capture_output=True, text=True)
            self.assertEqual(result.returncode, 2)
            self.assertIn("unsafe output path", result.stderr)
            self.assertEqual(image.read_bytes(), before)

            result = subprocess.run([sys.executable, str(OPTIMIZER), str(source), "--output", str(root), "--force"],
                                    capture_output=True, text=True)
            self.assertEqual(result.returncode, 2)
            self.assertEqual(image.read_bytes(), before)


if __name__ == "__main__":
    unittest.main()
