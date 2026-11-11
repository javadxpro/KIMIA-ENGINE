#!/usr/bin/env python3
"""Check OBJ material dependencies before packaging an asset tree.

KIMIA's OBJ loader tolerates missing MTLs/materials by substituting white
materials. This read-only checker flags those silent fallbacks and missing
map_Kd files. It follows KIMIA's subset: first mtllib, first material-name
word, and last map_Kd word. It does not validate geometry, decode textures,
inspect FBX, or prove how a scene looks. Paths outside --root are rejected.
"""
from __future__ import annotations

import argparse
import os
import sys
from pathlib import Path


def words(path: Path):
    """Yield the same whitespace-delimited statements the engine uses."""
    with path.open("r", encoding="utf-8", errors="surrogateescape") as stream:
        for number, line in enumerate(stream, 1):
            line = line.strip()
            if line and not line.startswith("#"):
                yield number, line.split()


def is_absolute_reference(value: str) -> bool:
    # Match the engine's Windows/Unix absolute-path detection on every host.
    return value.startswith(("/", "\\")) or (len(value) >= 2 and value[1] == ":")


def resolve_ref(parent: Path, ref: str, root: Path, location: str,
                errors: list[str], *, texture: bool = False) -> Path | None:
    if is_absolute_reference(ref):
        errors.append(f"{location}: absolute reference is not portable: {ref}")
        return None
    # The engine normalizes backslashes in MTL texture paths, but not mtllib.
    if not texture and "\\" in ref:
        errors.append(f"{location}: backslash in mtllib is not portable: {ref}")
        return None
    name = ref.replace("\\", "/") if texture else ref
    try:
        target = parent / name
        # Check the real target for containment, but retain the lexical path:
        # the engine resolves an MTL's textures relative to the MTL link's
        # directory, not the directory containing its symlink target.
        if not target.resolve().is_relative_to(root):
            errors.append(f"{location}: reference escapes asset root: {ref}")
            return None
        if not target.is_file():
            errors.append(f"{location}: missing file: {ref}")
            return None
        return target
    except (OSError, RuntimeError, ValueError) as exc:
        errors.append(f"{location}: cannot resolve {ref}: {exc}")
        return None


def check_obj(obj: Path, root: Path) -> list[str]:
    errors: list[str] = []
    library: tuple[int, str] | None = None
    used: dict[str, int] = {}
    current: str | None = None
    try:
        for number, tokens in words(obj):
            key = tokens[0]
            if key == "mtllib" and len(tokens) >= 2:
                if library is None:
                    library = (number, tokens[1])
                else:
                    errors.append(f"{obj}:{number}: extra mtllib ignored by KIMIA")
                if len(tokens) > 2 and not tokens[2].startswith("#"):
                    errors.append(f"{obj}:{number}: KIMIA reads only the first mtllib filename")
            elif key == "usemtl" and len(tokens) >= 2:
                current = tokens[1]
                if len(tokens) > 2 and not tokens[2].startswith("#"):
                    errors.append(f"{obj}:{number}: KIMIA reads only the first material-name word")
            elif key == "f" and len(tokens) >= 4 and current:
                used.setdefault(current, number)
    except (OSError, UnicodeError) as exc:
        return [f"{obj}: cannot read OBJ: {exc}"]

    if library is None:
        if used:
            errors.append(f"{obj}: materials used by faces but no mtllib; KIMIA substitutes white")
        return errors
    lib_line, lib_name = library
    mtl = resolve_ref(obj.parent, lib_name, root, f"{obj}:{lib_line}", errors)
    if mtl is None:
        return errors

    # KIMIA uses the first material of a given name and the final map_Kd
    # statement in it. Inspect only materials used by faces, like the renderer.
    materials: dict[str, tuple[int, tuple[int, str] | None]] = {}
    active: str | None = None
    try:
        for number, tokens in words(mtl):
            key = tokens[0]
            if key == "newmtl" and len(tokens) >= 2:
                name = tokens[1]
                if name in materials:
                    active = None
                else:
                    active = name
                    materials[name] = (number, None)
                if len(tokens) > 2 and not tokens[2].startswith("#"):
                    errors.append(f"{mtl}:{number}: KIMIA reads only the first material-name word")
            elif key == "map_Kd" and len(tokens) >= 2 and active is not None:
                materials[active] = (materials[active][0], (number, tokens[-1]))
    except (OSError, UnicodeError) as exc:
        errors.append(f"{mtl}: cannot read MTL: {exc}")
        return errors

    for name, line in used.items():
        if name not in materials:
            errors.append(f"{obj}:{line}: material {name!r} not found in {lib_name}; KIMIA substitutes white")
            continue
        texture_ref = materials[name][1]
        if texture_ref:
            texture_line, texture_name = texture_ref
            texture = resolve_ref(mtl.parent, texture_name, root, f"{mtl}:{texture_line}", errors, texture=True)
            if texture is not None and texture.suffix.lower() not in {".png", ".jpg", ".jpeg"}:
                errors.append(f"{mtl}:{texture_line}: texture outside PNG/JPEG asset policy: {texture_name}")
    return errors


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("paths", nargs="+", type=Path, help="OBJ files or directories to inspect recursively")
    parser.add_argument("--root", type=Path, default=Path.cwd(),
                        help="asset package root; dependencies must stay inside it (default: current directory)")
    args = parser.parse_args(argv)
    try:
        root = args.root.resolve()
    except (OSError, RuntimeError) as exc:
        print(f"OBJ material check: invalid root: {exc}", file=sys.stderr)
        return 2
    if not root.is_dir():
        print(f"OBJ material check: root is not a directory: {root}", file=sys.stderr)
        return 2
    errors: list[str] = []
    objs: set[Path] = set()
    for arg in args.paths:
        try:
            path = arg.absolute()
            if not path.resolve().is_relative_to(root):
                errors.append(f"input outside asset root: {arg}")
            elif path.is_file() and path.suffix.lower() == ".obj":
                objs.add(path)
            elif path.is_dir():
                def walk_error(exc: OSError) -> None:
                    errors.append(f"cannot scan directory: {exc}")

                for base, dirs, files in os.walk(path, followlinks=False, onerror=walk_error):
                    dirs.sort()
                    for dirname in dirs[:]:
                        directory = Path(base) / dirname
                        if directory.is_symlink():
                            errors.append(f"directory symlink not scanned: {directory}")
                            dirs.remove(dirname)
                    for filename in sorted(files):
                        item = Path(base) / filename
                        if item.suffix.lower() != ".obj":
                            continue
                        resolved = item.resolve()
                        if not resolved.is_relative_to(root):
                            errors.append(f"OBJ outside asset root: {item}")
                        elif not resolved.is_file():
                            errors.append(f"OBJ is not a file: {item}")
                        else:
                            objs.add(item)
            else:
                errors.append(f"input is not an OBJ or directory: {arg}")
        except (OSError, RuntimeError, ValueError) as exc:
            errors.append(f"cannot inspect {arg}: {exc}")
    if not objs:
        errors.append("no OBJ files found")
    for obj in sorted(objs):
        errors.extend(check_obj(obj, root))
    if errors:
        print(f"OBJ material check FAILED ({len(objs)} OBJ file(s)):", file=sys.stderr)
        for error in errors:
            print(f"  - {error}", file=sys.stderr)
        return 1
    print(f"OBJ material check passed: {len(objs)} OBJ file(s); geometry and texture decoding not checked")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
