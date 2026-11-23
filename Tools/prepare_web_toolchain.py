#!/usr/bin/env python3
"""Assemble a Linux x64 Emscripten source toolchain using permitted registries.

Uses integrity-pinned probe LLVM tools plus source-built wasm32 system libraries.
No APK/Android SDK. Does not change KNG's native format or any roadmap.
"""
import argparse
import hashlib
import importlib.util
import io
import json
import os
from pathlib import Path
import platform
import shlex
import shutil
import subprocess
import sys
import tarfile
import tempfile
import urllib.request

from fetch_wasm_probe_toolchain import extract_safe

ROOT = Path(__file__).resolve().parents[1]
COMMIT = '4e4223852a0835923411059a3929907d7df1232e'
SOURCE_SHA256 = '426911732c683c5940e3e089782d90d272ec2738c933e53593f9e9a65ff6aa96'
ZIG_VERSION = '0.15.2'


def prepare(destination, probe_tools):
    if platform.system() != 'Linux' or platform.machine() not in ('x86_64', 'AMD64'):
        raise ValueError('This bootstrap was verified only for Linux x64')
    if destination.exists():
        raise ValueError('Destination exists; use it or select a new directory')
    native = probe_tools / 'emscripten-6.0.9-linux-x64-tools/bin'
    shared = probe_tools / 'emscripten-6.0.9-lasm-shared/emscripten'
    if not (native / 'clang').is_file() or not (shared / 'node_modules').is_dir():
        raise ValueError('Run Tools/fetch_wasm_probe_toolchain.py first')
    if importlib.util.find_spec('ziglang') is None:
        raise ValueError('Install the pinned archiver: python3 -m pip install ziglang==0.15.2')
    version = subprocess.check_output([sys.executable, '-m', 'ziglang', 'version'], text=True).strip()
    if version != ZIG_VERSION:
        raise ValueError(f'Expected ziglang {ZIG_VERSION}, got {version}')
    node = shutil.which('node')
    if not node:
        raise ValueError('Node.js is required on the build machine')
    url = f'https://codeload.github.com/emscripten-core/emscripten/tar.gz/{COMMIT}'
    with urllib.request.urlopen(url, timeout=120) as response:
        data = response.read()
    if hashlib.sha256(data).hexdigest() != SOURCE_SHA256:
        raise ValueError('Emscripten source archive integrity mismatch')
    destination.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='.web-toolchain-', dir=destination.parent) as temporary:
        stage = Path(temporary) / 'toolchain'
        stage.mkdir()
        with tarfile.open(fileobj=io.BytesIO(data), mode='r:gz') as archive:
            extract_safe(archive, stage)
        source = stage / ('emscripten-' + COMMIT)
        source.rename(stage / 'emscripten')
        source = stage / 'emscripten'
        npm = shutil.which('npm')
        if not npm:
            raise ValueError('npm is required on the build machine for Emscripten JS tools')
        subprocess.run([npm, 'install', '--prefix', str(stage / 'js-tools'),
                        '--ignore-scripts', '--no-audit', '--no-fund',
                        'acorn@8.18.0', 'acorn-import-phases@1.0.4', 'html-minifier-terser@7.2.0'], check=True)
        (source / 'node_modules').symlink_to(destination / 'js-tools/node_modules', target_is_directory=True)
        subprocess.run([sys.executable, str(source / 'tools/maint/create_entry_points.py')], check=True)
        binaries = stage / 'bin'
        binaries.mkdir()
        for path in native.iterdir():
            (binaries / path.name).symlink_to(path)
        (binaries / 'clang++').symlink_to(native / 'clang')
        # Zig's LLVM archiver indexes WASM objects. GNU ar may omit their symbols.
        for name, command in [('llvm-ar', 'ar'), ('llvm-ranlib', 'ar -s')]:
            wrapper = binaries / name
            wrapper.write_text('#!/bin/sh\nexec ' + shlex.quote(sys.executable) + ' -m ziglang ' + command + ' "$@"\n')
            wrapper.chmod(0o755)
        # Absolute final paths are required: the staged directory is renamed.
        config = destination / '.emscripten'
        (stage / '.emscripten').write_text(
            f'LLVM_ROOT = {str(destination / "bin")!r}\n'
            f'BINARYEN_ROOT = {str(destination)!r}\n'
            f'NODE_JS = [{node!r}]\n'
            f'CACHE = {str(destination / "cache")!r}\n')
        (stage / 'env.sh').write_text(
            '# Generated build-machine environment; never ship it to players.\n'
            f'export EM_CONFIG={shlex.quote(str(config))}\n'
            f'export PATH={shlex.quote(str(destination / "emscripten"))}:"$PATH"\n'
            'export EMCC_CORES=2\n')
        (stage / 'source-lock.json').write_text(json.dumps({
            'source_url': url, 'sha256': SOURCE_SHA256, 'ziglang': ZIG_VERSION,
            'llvm_lock': str(ROOT / 'Tools/wasm_probe_toolchain.lock.json'),
            'purpose': 'source-built wasm32 C/C++ and KIMIA WebGL validation'}, indent=2) + '\n')
        os.rename(stage, destination)
    print('Prepared:', destination)
    print('Activate: source', destination / 'env.sh')
    print('System libraries will be compiled from source on first link; this may take minutes.')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out', type=Path, default=ROOT / 'build/web-toolchain')
    parser.add_argument('--probe-tools', type=Path, default=ROOT / 'build/wasm-probe-tools')
    args = parser.parse_args()
    try:
        prepare(args.out.resolve(), args.probe_tools.resolve())
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        parser.exit(1, f'Web toolchain setup failed: {error}\n')


if __name__ == '__main__':
    main()
