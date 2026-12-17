#!/usr/bin/env python3
"""Exercise the mobile texture budget in the asset-intake report."""
from __future__ import annotations

import json
import struct
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
TOOL = ROOT / "Tools" / "asset_intake.py"


def write_png_header(path: Path, width: int, height: int) -> None:
    # asset_intake intentionally reads dimensions from the PNG header only.
    header = (
        b"\x89PNG\r\n\x1a\n"
        + struct.pack(">I", 13)
        + b"IHDR"
        + struct.pack(">II", width, height)
        + bytes((8, 6, 0, 0, 0))
        + b"\x00\x00\x00\x00"
    )
    path.write_bytes(header)


class AssetIntakeMobileBudgetTests(unittest.TestCase):
    def test_mobile_profile_flags_texture_above_1024_but_desktop_does_not(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            write_png_header(root / "just_over_mobile.png", 1025, 1024)
            manifest = root / "manifest.json"

            mobile = subprocess.run(
                [sys.executable, str(TOOL), str(root), "--mobile", "--json", str(manifest)],
                capture_output=True,
                text=True,
                check=False,
            )
            self.assertEqual(mobile.returncode, 0, mobile.stderr)
            report = json.loads(manifest.read_text(encoding="utf-8"))
            self.assertEqual(report["summary"]["over_budget_files"], ["just_over_mobile.png"])
            self.assertEqual(report["summary"]["budget_profile"], "mobile")
            self.assertEqual(report["summary"]["texture_limit_px"], 1024)
            self.assertIn("texture 1025x1024 > 1024px", report["files"][0]["over_budget"][0])

            desktop = subprocess.run(
                [sys.executable, str(TOOL), str(root), "--budget"],
                capture_output=True,
                text=True,
                check=False,
            )
            self.assertEqual(desktop.returncode, 0, desktop.stderr)
            self.assertIn("over budget: none", desktop.stdout)


if __name__ == "__main__":
    unittest.main()
