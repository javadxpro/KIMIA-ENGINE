#!/usr/bin/env python3
"""Fetch integrity-pinned LLVM and header packages from npm, without npm scripts.
Requires Python zstandard. Linux x64 only. Not a full Emscripten installation.
"""
import argparse
import base64
import hashlib
import io
import json
import os
from pathlib import Path
import tarfile
import tempfile
import urllib.request

ROOT = Path(__file__).resolve().parents[1]


def extract_safe(archive, destination):
    destination = destination.resolve()
    for member in archive:
        target = (destination / member.name).resolve()
        if not target.is_relative_to(destination) or member.isdev() or member.isfifo():
            raise ValueError('Unsafe archive member: ' + member.name)
        if member.issym() and not (target.parent / member.linkname).resolve().is_relative_to(destination):
            raise ValueError('Unsafe symbolic link')
        if member.islnk() and not (destination / member.linkname).resolve().is_relative_to(destination):
            raise ValueError('Unsafe hard link')
        archive.extract(member, destination)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out', type=Path, default=ROOT / 'build/wasm-probe-tools')
    args = parser.parse_args()
    import zstandard
    if args.out.exists():
        parser.error('Destination exists; use the installed tools or choose a new directory')
    lock = json.loads((ROOT / 'Tools/wasm_probe_toolchain.lock.json').read_text())
    args.out.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='.wasm-tools-', dir=args.out.parent) as temporary:
        stage = Path(temporary) / 'tools'
        stage.mkdir()
        for package in lock['packages']:
            request = urllib.request.Request(package['url'], headers={'User-Agent': 'KIMIA probe bootstrap'})
            with urllib.request.urlopen(request, timeout=120) as response:
                data = response.read()
            actual = base64.b64encode(hashlib.sha512(data).digest()).decode()
            if 'sha512-' + actual != package['integrity']:
                raise ValueError('npm package integrity mismatch: ' + package['name'])
            with tarfile.open(fileobj=io.BytesIO(data), mode='r:gz') as archive:
                compressed = archive.extractfile('package/' + package['archive']).read()
            if hashlib.sha256(compressed).hexdigest() != package['sha256']:
                raise ValueError('Tool archive integrity mismatch')
            with zstandard.ZstdDecompressor().stream_reader(io.BytesIO(compressed)) as reader:
                with tarfile.open(fileobj=reader, mode='r|') as archive:
                    extract_safe(archive, stage)
            print('Verified:', package['name'], package['version'])
        os.rename(stage, args.out)
    print('Installed probe tools:', args.out)


if __name__ == '__main__':
    main()
