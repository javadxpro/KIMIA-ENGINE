#!/usr/bin/env python3
"""Check the expected files emitted by an Emscripten WebGL build.

This is an artifact-packaging smoke check only. It does not run a browser,
create a WebGL context, or prove that the game rendered successfully.
"""
from __future__ import annotations

import argparse
import sys
from pathlib import Path

TARGETS = {
    "webgl": "kimia_webgl",
    "street": "kimia_street_demo",
}
COMMON_FILES = ("webrtc-peer.js", "qrcode-generator.js", "touch-stick.js", "game-audio.js")


def check_target(build_dir: Path, target: str) -> list[str]:
    errors: list[str] = []
    for suffix in (".html", ".js", ".wasm", ".data"):
        path = build_dir / f"{target}{suffix}"
        if not path.is_file():
            errors.append(f"missing: {path.name}")
        elif path.stat().st_size == 0:
            errors.append(f"empty: {path.name}")

    for name in COMMON_FILES:
        path = build_dir / name
        if not path.is_file() or path.stat().st_size == 0:
            errors.append(f"missing or empty: {name}")

    html_path = build_dir / f"{target}.html"
    js_path = build_dir / f"{target}.js"
    if html_path.is_file():
        html = html_path.read_text(encoding="utf-8", errors="replace")
        for referenced in (f"{target}.js", *COMMON_FILES):
            if referenced not in html:
                errors.append(f"{html_path.name} does not reference {referenced}")

    if js_path.is_file():
        js = js_path.read_text(encoding="utf-8", errors="replace")
        for referenced in (f"{target}.wasm", f"{target}.data"):
            if referenced not in js:
                errors.append(f"{js_path.name} does not reference {referenced}")

    return errors


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--build-dir",
        type=Path,
        default=Path("out/build/webgl-release/bin"),
        help="directory containing the generated HTML/JS/WASM/data files",
    )
    parser.add_argument(
        "--target",
        choices=("all", *TARGETS),
        default="all",
        help="which generated page to validate (default: all)",
    )
    args = parser.parse_args(argv)
    build_dir = args.build_dir.resolve()
    targets = TARGETS.values() if args.target == "all" else (TARGETS[args.target],)
    errors: list[str] = []
    for target in targets:
        errors.extend(check_target(build_dir, target))

    if errors:
        print(f"WebGL artifact check FAILED in {build_dir}:", file=sys.stderr)
        for error in errors:
            print(f"  - {error}", file=sys.stderr)
        print(
            "This check validates packaging only; it does not replace a real-browser smoke test.",
            file=sys.stderr,
        )
        return 1

    print(f"WebGL artifact check passed (packaging only): {build_dir}")
    for target in targets:
        files = [build_dir / f"{target}{suffix}" for suffix in (".html", ".js", ".wasm", ".data")]
        total = sum(path.stat().st_size for path in files)
        print(f"  {target}: {total:,} bytes across HTML/JS/WASM/data")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
