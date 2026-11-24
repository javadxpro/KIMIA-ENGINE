#!/usr/bin/env python3
"""Exercise the static web-package script with a synthetic artifact fixture."""
from __future__ import annotations

import os
import subprocess
import tarfile
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
PACKAGER = ROOT / "Tools" / "package_street_web_release.sh"
REQUIRED = {
    "kimia_street_demo.html",
    "kimia_street_demo.js",
    "kimia_street_demo.wasm",
    "kimia_street_demo.data",
    "webrtc-peer.js",
    "qrcode-generator.js",
    "touch-stick.js",
    "game-audio.js",
    "serve.sh",
    "serve.cmd",
    "README.txt",
    "MANIFEST.sha256",
}


class StreetWebReleasePackageTests(unittest.TestCase):
    def test_packages_existing_artifacts_without_building(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            build_dir = root / "build"
            release_dir = root / "release"
            build_dir.mkdir()
            (build_dir / "kimia_street_demo.html").write_text(
                '<script src="kimia_street_demo.js"></script>'
                '<script src="qrcode-generator.js"></script>'
                '<script src="webrtc-peer.js"></script>'
                '<script src="touch-stick.js"></script>'
                '<script src="game-audio.js"></script>',
                encoding="utf-8",
            )
            (build_dir / "kimia_street_demo.js").write_text(
                'var wasm="kimia_street_demo.wasm", data="kimia_street_demo.data";',
                encoding="utf-8",
            )
            for name in (
                "kimia_street_demo.wasm",
                "kimia_street_demo.data",
                "webrtc-peer.js",
                "qrcode-generator.js",
                "touch-stick.js",
                "game-audio.js",
            ):
                (build_dir / name).write_bytes(b"fixture")

            env = os.environ.copy()
            env["KIMIA_WEB_BUILD_DIR"] = str(build_dir)
            env["KIMIA_WEB_PACKAGE_OUT"] = str(release_dir)
            result = subprocess.run(
                ["bash", str(PACKAGER)],
                cwd=ROOT,
                env=env,
                capture_output=True,
                text=True,
                check=False,
            )
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            archives = list(release_dir.glob("*.tar.gz"))
            self.assertEqual(len(archives), 1)
            with tarfile.open(archives[0], "r:gz") as archive:
                packaged = {
                    Path(member.name).name
                    for member in archive.getmembers()
                    if member.isfile()
                }
            self.assertTrue(REQUIRED.issubset(packaged), sorted(REQUIRED - packaged))
            self.assertFalse(any(release_dir.glob("*.zip")))


if __name__ == "__main__":
    unittest.main()
