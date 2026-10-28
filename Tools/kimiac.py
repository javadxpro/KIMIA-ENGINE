#!/usr/bin/env python3
"""KIMIA Game Language (KGL) MVP: validate/build a declarative .kgame project."""
from __future__ import annotations

import argparse
import os
import re
import shlex
import shutil
import subprocess
import sys
from dataclasses import dataclass
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SUPPORTED_WEB_WORLDS = {"Worlds/street_iran.kimia"}


@dataclass(frozen=True)
class GameProject:
    game_id: str
    title: str
    world: str
    target: str
    source: Path


def parse_project(source: Path) -> GameProject:
    values: dict[str, str] = {}
    header_seen = False
    for line_number, raw in enumerate(source.read_text(encoding="utf-8").splitlines(), 1):
        try:
            words = shlex.split(raw, comments=True, posix=True)
        except ValueError as exc:
            raise ValueError(f"{source}:{line_number}: {exc}") from exc
        if not words:
            continue
        if not header_seen:
            if words != ["KIMIA_GAME", "1"]:
                raise ValueError(f"{source}:{line_number}: expected 'KIMIA_GAME 1' header")
            header_seen = True
            continue
        if len(words) != 2:
            raise ValueError(f"{source}:{line_number}: expected '<field> <value>'")
        field, value = words
        if field not in {"game", "title", "world", "target"}:
            raise ValueError(f"{source}:{line_number}: unknown field '{field}'")
        if field in values:
            raise ValueError(f"{source}:{line_number}: duplicate field '{field}'")
        values[field] = value

    if not header_seen:
        raise ValueError(f"{source}: missing 'KIMIA_GAME 1' header")
    for required in ("game", "title", "world", "target"):
        if required not in values:
            raise ValueError(f"{source}: missing required field '{required}'")
    if not re.fullmatch(r"[a-z][a-z0-9-]{1,47}", values["game"]):
        raise ValueError(f"{source}: game id must be 2-48 lowercase letters, digits, or hyphens")
    if not values["title"].strip():
        raise ValueError(f"{source}: title cannot be empty")
    if values["target"] != "web":
        raise ValueError(f"{source}: KGL v1 supports target 'web' only")
    if values["world"] not in SUPPORTED_WEB_WORLDS:
        supported = ", ".join(sorted(SUPPORTED_WEB_WORLDS))
        raise ValueError(f"{source}: target 'web' currently supports world: {supported}")
    return GameProject(values["game"], values["title"], values["world"], values["target"], source.resolve())


def validate_world_assets(project: GameProject) -> None:
    world = (ROOT / project.world).resolve()
    if not world.is_relative_to(ROOT.resolve()):
        raise ValueError(f"world path escapes the project root: {project.world}")
    if not world.is_file():
        raise ValueError(f"world file does not exist: {project.world}")
    subprocess.run(
        [sys.executable, str(ROOT / "Tools/check_world_assets.py"), "--root", str(ROOT), project.world],
        cwd=ROOT,
        check=True,
    )


def run_checked(command: list[str], *, cwd: Path, env: dict[str, str]) -> None:
    print("+", shlex.join(command), flush=True)
    subprocess.run(command, cwd=cwd, env=env, check=True)


def build_project(project: GameProject, jobs: int, out_dir: Path | None) -> None:
    emsdk = os.environ.get("EMSDK", "")
    toolchain = Path(emsdk) / "upstream/emscripten/cmake/Modules/Platform/Emscripten.cmake"
    if not emsdk or not toolchain.is_file() or not shutil.which("em++"):
        raise RuntimeError("Emscripten is not active; source the SDK's emsdk_env.sh in this terminal first")
    if not shutil.which("cmake"):
        raise RuntimeError("CMake is not on PATH")

    validate_world_assets(project)
    env = os.environ.copy()
    if out_dir is not None:
        env["KIMIA_WEB_PACKAGE_OUT"] = str(out_dir.resolve())
    run_checked(["cmake", "--preset", "webgl-release"], cwd=ROOT, env=env)
    run_checked(
        ["cmake", "--build", "--preset", "webgl-release", "--target", "kimia_webgl_light_demo", "--parallel", str(jobs)],
        cwd=ROOT,
        env=env,
    )
    run_checked(
        [sys.executable, str(ROOT / "Tools/check_webgl_artifacts.py"), "--build-dir", "out/build/webgl-release/bin", "--target", "street"],
        cwd=ROOT,
        env=env,
    )
    run_checked(["bash", str(ROOT / "Tools/package_street_web_release.sh")], cwd=ROOT, env=env)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(prog="kimiac", description=__doc__)
    sub = parser.add_subparsers(dest="command", required=True)
    validate = sub.add_parser("validate", help="parse a .kgame file and validate its referenced assets")
    validate.add_argument("project", type=Path)
    build = sub.add_parser("build", help="build and package a .kgame project for browser delivery")
    build.add_argument("project", type=Path)
    build.add_argument("--jobs", type=int, default=2)
    build.add_argument("--out-dir", type=Path, default=None)
    args = parser.parse_args(argv)
    source = args.project if args.project.is_absolute() else ROOT / args.project
    try:
        project = parse_project(source)
        print(f"KGL v1: {project.title} ({project.game_id}) -> {project.target}")
        if args.command == "validate":
            validate_world_assets(project)
        else:
            if not 1 <= args.jobs <= 64:
                raise ValueError("--jobs must be between 1 and 64")
            build_project(project, args.jobs, args.out_dir)
    except (OSError, ValueError, subprocess.CalledProcessError, RuntimeError) as exc:
        print(f"kimiac: error: {exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
