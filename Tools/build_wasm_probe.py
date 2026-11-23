#!/usr/bin/env python3
"""Compile the small KIMIA wasm32/WebGL2 probe with a supplied LLVM/sysroot.

Not a full Emscripten replacement: no libc, libc++, filesystem or ports linked.
"""
import argparse
from pathlib import Path
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[1]

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--clang', type=Path, required=True)
    parser.add_argument('--sysroot', type=Path, required=True)
    parser.add_argument('--out', type=Path, default=ROOT / 'build/wasm-portability-probe')
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    command = [str(args.clang.resolve()), '--target=wasm32-unknown-emscripten',
               '--sysroot=' + str(args.sysroot.resolve()), '-isystem', str(args.sysroot.resolve() / 'include/c++/v1'),
               '-std=c++17', '-O2', '-Wall', '-Wextra', '-Werror', '-nostdlib',
               '-I' + str(ROOT / 'Engine/Math/include'), '-I' + str(ROOT / 'Engine/Core/include'),
               '-Wl,--no-entry']
    for name in ['reset', 'step', 'position_x', 'position_y', 'tick_count']:
        command.append('-Wl,--export=' + name)
    command.extend([str(ROOT / 'Examples/WasmPortabilityProbe/main.cpp'), '-o', str(args.out / 'probe.wasm')])
    subprocess.run(command, check=True)
    shutil.copy2(ROOT / 'Examples/WasmPortabilityProbe/index.html', args.out / 'index.html')
    print('Built local C++/WASM probe:', args.out)

if __name__ == '__main__':
    main()
