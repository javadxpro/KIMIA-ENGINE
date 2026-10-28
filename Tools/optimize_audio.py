#!/usr/bin/env python3
"""Create Ogg Vorbis copies of WAV/MP3/OGG/FLAC assets with FFmpeg.

The original tree is never modified. Ogg Vorbis is supported by KIMIA's audio
loader. This is lossy: check listening quality before shipping. It does not
change world references, loop points, trim length or guarantee smaller output.
"""
from __future__ import annotations

import argparse
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

EXTENSIONS = {".wav", ".mp3", ".ogg", ".flac"}


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("input", type=Path, help="directory containing source audio")
    parser.add_argument("--output", type=Path, required=True, help="directory for Ogg copies")
    parser.add_argument("--quality", type=int, default=4, choices=range(0, 11), help="Vorbis quality 0–10 (default 4)")
    parser.add_argument("--ffmpeg", help="path to FFmpeg (default: search PATH)")
    parser.add_argument("--force", action="store_true", help="replace existing outputs")
    args = parser.parse_args(argv)

    if not args.input.is_dir():
        print(f"audio optimizer: source is not a directory: {args.input}", file=sys.stderr)
        return 2
    source_root, output_root = args.input.resolve(), args.output.resolve()
    if output_root == source_root or source_root.is_relative_to(output_root):
        print("audio optimizer: output must not equal or contain the source directory", file=sys.stderr)
        return 2
    ffmpeg = args.ffmpeg or shutil.which("ffmpeg")
    if not ffmpeg:
        print("audio optimizer: FFmpeg with libvorbis is required", file=sys.stderr)
        return 2

    sources = sorted((path for path in source_root.rglob("*")
                      if path.is_file() and path.suffix.lower() in EXTENSIONS
                      and not path.resolve().is_relative_to(output_root)),
                     key=lambda path: path.relative_to(source_root).as_posix())
    if not sources:
        print("audio optimizer: no supported audio files found", file=sys.stderr)
        return 1
    planned = [(source, (output_root / source.relative_to(source_root)).with_suffix(".ogg")) for source in sources]
    destinations = [destination for _, destination in planned]
    if len(set(destinations)) != len(destinations):
        print("audio optimizer: multiple inputs would produce the same output path", file=sys.stderr)
        return 2
    for destination in destinations:
        if destination.is_symlink() or not destination.resolve().is_relative_to(output_root):
            print(f"audio optimizer: unsafe output path: {destination}", file=sys.stderr)
            return 2
        if destination.exists() and not args.force:
            print(f"audio optimizer: output exists; pass --force: {destination}", file=sys.stderr)
            return 2

    try:
        source_bytes = output_bytes = 0
        for source, destination in planned:
            destination.parent.mkdir(parents=True, exist_ok=True)
            with tempfile.NamedTemporaryFile(dir=destination.parent, suffix=".ogg", delete=False) as temp:
                temporary = Path(temp.name)
            try:
                subprocess.run([ffmpeg, "-nostdin", "-v", "error", "-y", "-i", str(source),
                                "-map", "0:a:0", "-vn", "-map_metadata", "-1", "-c:a", "libvorbis",
                                "-q:a", str(args.quality), str(temporary)], check=True)
                if temporary.stat().st_size == 0:
                    raise RuntimeError(f"empty output: {destination}")
                size = temporary.stat().st_size
                os.chmod(temporary, 0o644)
                os.replace(temporary, destination)
            finally:
                temporary.unlink(missing_ok=True)
            source_bytes += source.stat().st_size
            output_bytes += size
            print(f"{source.relative_to(source_root)} -> {destination.relative_to(output_root)}: {size:,} bytes")
    except (OSError, subprocess.CalledProcessError, RuntimeError) as error:
        print(f"audio optimizer: {error}", file=sys.stderr)
        return 1
    change = 100.0 * (1.0 - output_bytes / source_bytes) if source_bytes else 0.0
    print(f"Optimized {len(planned)} audio file(s): {source_bytes:,} -> {output_bytes:,} bytes "
          f"({change:.1f}% reduction); originals unchanged.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
