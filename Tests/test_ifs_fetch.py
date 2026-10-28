#!/usr/bin/env python3
"""Tests for verified IFS archive extraction, without downloading the large pack."""
from __future__ import annotations

import hashlib
import importlib.util
import io
import tarfile
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("ifs_fetch", ROOT / "Tools" / "fetch_ifs_assets.py")
module = importlib.util.module_from_spec(spec)
spec.loader.exec_module(module)

COMMIT = "a" * 40
PREFIX = f"IFS-{COMMIT}/"


def entry(name: str, content: bytes) -> dict:
    sha = hashlib.sha1(f"blob {len(content)}\0".encode() + content).hexdigest()
    return {"path": name, "size": len(content), "git_blob_sha1": sha}


def archive(files: list[tuple[str, bytes]]) -> io.BytesIO:
    stream = io.BytesIO()
    with tarfile.open(fileobj=stream, mode="w:gz") as out:
        for name, content in files:
            info = tarfile.TarInfo(PREFIX + name)
            info.size = len(content)
            out.addfile(info, io.BytesIO(content))
    stream.seek(0)
    return stream


class FetchTests(unittest.TestCase):
    def test_verifies_all_files_and_preserves_paths(self):
        data = b"asset"
        with tempfile.TemporaryDirectory() as directory:
            dest = Path(directory)
            result = module.extract_verified(archive([("assets/a file.png", data)]), dest, COMMIT,
                                             [entry("assets/a file.png", data)])
            self.assertEqual(result, 1)
            self.assertEqual((dest / "assets/a file.png").read_bytes(), data)

    def test_rejects_missing_tampered_and_traversal(self):
        with tempfile.TemporaryDirectory() as directory:
            base = Path(directory) / "output"
            base.mkdir()
            with self.assertRaisesRegex(ValueError, "missing"):
                module.extract_verified(archive([]), base, COMMIT, [entry("a", b"a")])
            with self.assertRaisesRegex(ValueError, "hash mismatch"):
                module.extract_verified(archive([("a", b"b")]), base, COMMIT, [entry("a", b"a")])
            with self.assertRaisesRegex(ValueError, "unsafe manifest path"):
                module.extract_verified(archive([]), base, COMMIT, [entry("../escape", b"a")])
            self.assertFalse((base.parent / "escape").exists())

    def test_rejects_unexpected_and_duplicate_entries(self):
        data = b"a"
        with tempfile.TemporaryDirectory() as directory:
            with self.assertRaisesRegex(ValueError, "unexpected"):
                module.extract_verified(archive([("else", data)]), Path(directory), COMMIT, [entry("a", data)])
            with self.assertRaisesRegex(ValueError, "duplicate"):
                module.extract_verified(archive([("a", data), ("a", data)]), Path(directory), COMMIT,
                                        [entry("a", data)])


if __name__ == "__main__":
    unittest.main()
