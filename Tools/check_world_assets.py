#!/usr/bin/env python3
"""Verify that local asset paths referenced by KIMIA world files exist."""
from __future__ import annotations

import argparse
import shlex
import sys
from pathlib import Path

ASSET_SUFFIXES = {
    ".fbx", ".obj", ".mtl", ".gltf", ".glb",
    ".png", ".jpg", ".jpeg", ".tga", ".bmp",
    ".wav", ".ogg", ".mp3", ".flac",
}
ASSET_PREFIXES = ("assets/", "Worlds/", "IFS-source/", "derived/")


def referenced_assets(world: Path) -> list[tuple[int, str]]:
    found: set[tuple[int, str]] = set()
    for line_number, line in enumerate(world.read_text(encoding="utf-8").splitlines(), 1):
        try:
            tokens = shlex.split(line, comments=True)
        except ValueError as error:
            raise ValueError(f"{world}:{line_number}: {error}") from error
        for token in tokens:
            normalized = token.replace("\\", "/")
            if normalized.startswith(ASSET_PREFIXES) and Path(normalized).suffix.lower() in ASSET_SUFFIXES:
                found.add((line_number, normalized))
    return sorted(found)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "worlds",
        nargs="*",
        type=Path,
        default=[Path("Worlds/street_iran.kimia")],
        help="world files to check (default: Worlds/street_iran.kimia)",
    )
    parser.add_argument(
        "--root",
        type=Path,
        default=Path(__file__).resolve().parents[1],
        help="project root used to resolve relative asset paths",
    )
    args = parser.parse_args(argv)
    root = args.root.resolve()
    errors: list[str] = []
    checked = 0
    for world_arg in args.worlds:
        world = world_arg if world_arg.is_absolute() else root / world_arg
        if not world.is_file():
            errors.append(f"world file missing: {world}")
            continue
        try:
            refs = referenced_assets(world)
        except (OSError, ValueError) as error:
            errors.append(str(error))
            continue
        for line_number, ref in refs:
            checked += 1
            if not (root / ref).is_file():
                errors.append(f"{world}:{line_number}: missing asset: {ref}")

    if errors:
        print("World asset reference check FAILED:", file=sys.stderr)
        for error in errors:
            print(f"  - {error}", file=sys.stderr)
        return 1
    print(f"World asset reference check passed: {checked} references in {len(args.worlds)} world(s)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
