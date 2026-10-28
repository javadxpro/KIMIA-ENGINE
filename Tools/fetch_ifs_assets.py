#!/usr/bin/env python3
"""Fetch the pinned IFS asset repository outside KIMIA-ENGINE and verify every blob.

Requires network access to codeload.github.com. Never overwrites an existing
folder and never places the 936 MiB source pack in the engine repository.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import sys
import tarfile
import tempfile
import urllib.request
from pathlib import Path, PurePosixPath
from typing import BinaryIO

ROOT = Path(__file__).resolve().parents[1]
MANIFEST = Path(__file__).with_name("ifs_source_manifest.json")


def extract_verified(stream: BinaryIO, destination: Path, commit: str, entries: list[dict]) -> int:
    """Extract regular files only and verify size and Git blob hash against the manifest."""
    expected = {item["path"]: item for item in entries}
    if len(expected) != len(entries):
        raise ValueError("duplicate manifest path")
    for name in expected:
        path = PurePosixPath(name)
        if path.is_absolute() or not path.parts or any(p in (".", "..") for p in path.parts):
            raise ValueError(f"unsafe manifest path: {name}")
    prefix = f"IFS-{commit}/"
    seen: set[str] = set()
    with tarfile.open(fileobj=stream, mode="r|gz") as archive:
        for member in archive:
            name = member.name
            if member.isdir():
                continue
            if not member.isfile() or not name.startswith(prefix):
                raise ValueError(f"unexpected archive member: {name}")
            relative = name[len(prefix):]
            item = expected.get(relative)
            if item is None or relative in seen or member.size != item["size"]:
                raise ValueError(f"unexpected, duplicate or wrong-size file: {name}")
            target = destination.joinpath(*PurePosixPath(relative).parts)
            target.parent.mkdir(parents=True, exist_ok=True)
            digest = hashlib.sha1(f"blob {member.size}\0".encode())
            contents = archive.extractfile(member)
            if contents is None:
                raise ValueError(f"cannot read: {name}")
            with contents, target.open("xb") as output:
                for chunk in iter(lambda: contents.read(1024 * 1024), b""):
                    digest.update(chunk)
                    output.write(chunk)
            if digest.hexdigest() != item["git_blob_sha1"]:
                raise ValueError(f"hash mismatch: {relative}")
            seen.add(relative)
    missing = expected.keys() - seen
    if missing:
        raise ValueError(f"archive is missing {len(missing)} file(s), e.g. {min(missing)}")
    return len(seen)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("destination", type=Path, help="new folder outside the engine repository")
    args = parser.parse_args()
    destination = args.destination.absolute()
    resolved = destination.resolve()
    if resolved == ROOT or resolved.is_relative_to(ROOT):
        parser.error("destination must be outside the engine repository")
    if destination.exists() or destination.is_symlink():
        parser.error("destination already exists; choose a new folder")
    try:
        manifest = json.loads(MANIFEST.read_text(encoding="utf-8"))
        commit = manifest["commit"]
        if len(commit) != 40 or any(ch not in "0123456789abcdef" for ch in commit):
            raise ValueError("invalid manifest commit")
        url = f"https://codeload.github.com/javadxpro/IFS/tar.gz/{commit}"
        destination.parent.mkdir(parents=True, exist_ok=True)
        print(f"Downloading IFS {commit}; this is a large download.", flush=True)
        with tempfile.TemporaryDirectory(prefix=".kimia-ifs-", dir=destination.parent) as temporary:
            temp_path = Path(temporary) / "assets"
            temp_path.mkdir()
            request = urllib.request.Request(url, headers={"User-Agent": "KIMIA-ENGINE asset fetcher"})
            with urllib.request.urlopen(request, timeout=120) as response:
                count = extract_verified(response, temp_path, commit, manifest["files"])
            if destination.exists() or destination.is_symlink():
                raise FileExistsError(f"destination appeared during download: {destination}")
            os.rename(temp_path, destination)
        print(f"Verified {count} files into {destination}; original Git blobs match the pinned manifest.")
    except (OSError, ValueError, KeyError, tarfile.TarError) as error:
        print(f"IFS fetch failed: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
