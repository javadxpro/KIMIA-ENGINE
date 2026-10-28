#!/usr/bin/env python3
"""Create size-capped image variants without modifying source assets.

Requires ImageMagick (`magick` on current releases, or `convert` + `identify`
on ImageMagick 6). The output mirrors the input tree and keeps source files
untouched. Supports PNG/JPEG textures; it does not modify FBX/OBJ/audio.

Example:
  python3 Tools/optimize_assets.py assets/ifs --output assets/ifs/mobile \
      --max-dimension 1024 --force
"""
from __future__ import annotations

import argparse
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

IMAGE_EXTENSIONS = {".png", ".jpg", ".jpeg"}


def imagemagick_commands() -> tuple[list[str], list[str]] | None:
    magick = shutil.which("magick")
    if magick:
        return [magick, "convert"], [magick, "identify"]
    convert = shutil.which("convert")
    identify = shutil.which("identify")
    if convert and identify:
        return [convert], [identify]
    return None


def image_dimensions(command: list[str], path: Path) -> tuple[int, int]:
    result = subprocess.run(
        [*command, "-format", "%w %h", str(path)],
        check=True,
        capture_output=True,
        text=True,
    )
    width_text, height_text = result.stdout.strip().split()
    return int(width_text), int(height_text)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("input", type=Path, help="source asset directory (never modified)")
    parser.add_argument("--output", required=True, type=Path, help="destination directory for optimized copies")
    parser.add_argument("--max-dimension", type=int, default=1024, help="maximum width/height in pixels (default: 1024)")
    parser.add_argument("--jpeg-quality", type=int, default=88, help="JPEG output quality, 1-100 (default: 88)")
    parser.add_argument("--strip-metadata", action="store_true", help="remove metadata from generated copies")
    parser.add_argument("--force", action="store_true", help="allow replacing files already in the output directory")
    args = parser.parse_args(argv)

    if args.max_dimension < 1:
        parser.error("--max-dimension must be positive")
    if not 1 <= args.jpeg_quality <= 100:
        parser.error("--jpeg-quality must be between 1 and 100")
    if not args.input.is_dir():
        print(f"asset optimizer: source is not a directory: {args.input}", file=sys.stderr)
        return 2

    source_root = args.input.resolve()
    output_root = args.output.resolve()
    if output_root == source_root or source_root.is_relative_to(output_root):
        print("asset optimizer: output must not equal or contain the source directory", file=sys.stderr)
        return 2
    try:
        output_root.relative_to(source_root)
        output_is_inside_source = True
    except ValueError:
        output_is_inside_source = False

    tools = imagemagick_commands()
    if tools is None:
        print("asset optimizer: ImageMagick is required (magick, or convert + identify)", file=sys.stderr)
        return 2
    convert_command, identify_command = tools

    sources = []
    for path in source_root.rglob("*"):
        if not path.is_file() or path.suffix.lower() not in IMAGE_EXTENSIONS:
            continue
        resolved = path.resolve()
        if output_is_inside_source:
            try:
                resolved.relative_to(output_root)
                continue
            except ValueError:
                pass
        sources.append(path)
    sources.sort(key=lambda item: item.relative_to(source_root).as_posix())
    if not sources:
        print(f"asset optimizer: no PNG/JPEG textures found under {source_root}", file=sys.stderr)
        return 1

    planned = [(source, output_root / source.relative_to(source_root)) for source in sources]
    for _, destination in planned:
        if destination.is_symlink() or not destination.resolve().is_relative_to(output_root):
            print(f"asset optimizer: unsafe output path: {destination}", file=sys.stderr)
            return 2
    existing = [destination for _, destination in planned if destination.exists()]
    if existing and not args.force:
        print("asset optimizer: refusing to overwrite existing output(s); pass --force:", file=sys.stderr)
        for destination in existing:
            print(f"  {destination}", file=sys.stderr)
        return 2

    try:
        output_root.mkdir(parents=True, exist_ok=True)
        source_total = 0
        output_total = 0
        for source, destination in planned:
            destination.parent.mkdir(parents=True, exist_ok=True)
            source_total += source.stat().st_size
            options = ["-auto-orient", "-resize", f"{args.max_dimension}x{args.max_dimension}>"]
            if args.strip_metadata:
                options.append("-strip")
            if source.suffix.lower() == ".png":
                options.extend(["-define", "png:compression-level=9"])
            else:
                options.extend(["-sampling-factor", "4:2:0", "-quality", str(args.jpeg_quality)])
            # Convert beside the destination, validate, then replace atomically. This
            # protects existing outputs and hard-linked source files on failure.
            with tempfile.NamedTemporaryFile(dir=destination.parent, suffix=destination.suffix, delete=False) as temp:
                temporary = Path(temp.name)
            try:
                subprocess.run([*convert_command, str(source), *options, str(temporary)], check=True)
                width, height = image_dimensions(identify_command, temporary)
                if width < 1 or height < 1 or width > args.max_dimension or height > args.max_dimension:
                    raise RuntimeError(f"invalid optimizer output: {destination} ({width}x{height})")
                size = temporary.stat().st_size
                os.chmod(temporary, 0o644)
                os.replace(temporary, destination)
            finally:
                temporary.unlink(missing_ok=True)
            output_total += size
            print(f"{source.relative_to(source_root)}: {width}x{height}, {size:,} bytes")
    except (OSError, subprocess.CalledProcessError, RuntimeError, ValueError) as error:
        print(f"asset optimizer: {error}", file=sys.stderr)
        return 1

    saved = source_total - output_total
    percentage = 0.0 if source_total == 0 else 100.0 * saved / source_total
    print(
        f"Optimized {len(planned)} texture(s): {source_total:,} -> {output_total:,} bytes "
        f"({percentage:.1f}% smaller); originals unchanged."
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
