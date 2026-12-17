#!/usr/bin/env python3
"""Experimental Linux-only atomic directory publication for trusted trial inputs.

Not part of KIMIA. Copies source inputs, runs KIMIA's decoders/converter on the
copy, then publishes the entire package with renameat2(RENAME_NOREPLACE).
A terminated process or machine can leave a hidden staging directory; do not
use on untrusted, concurrently modified trees or treat it as a security sandbox.
"""
import argparse
import ctypes
import hashlib
import json
import os
import shutil
import stat
import subprocess
import tempfile
from pathlib import Path

libc = ctypes.CDLL(None, use_errno=True)


def no_replace(src, dst):
    if not hasattr(libc, 'renameat2'):
        raise RuntimeError('renameat2 unavailable; refusing non-atomic fallback')
    libc.renameat2.argtypes = [ctypes.c_int, ctypes.c_char_p, ctypes.c_int, ctypes.c_char_p, ctypes.c_uint]
    libc.renameat2.restype = ctypes.c_int
    if libc.renameat2(-100, os.fsencode(src), -100, os.fsencode(dst), 1) != 0:
        err = ctypes.get_errno()
        raise OSError(err, os.strerror(err), str(dst))


def package(source, destination, binary, selected):
    source = Path(source).resolve(strict=True)
    destination = Path(destination).absolute()
    parent = destination.parent.resolve(strict=True)
    destination = parent / destination.name
    binary = Path(binary).resolve(strict=True)
    if not source.is_dir() or not parent.is_dir() or destination.name in ('', '.', '..'):
        raise ValueError('invalid source or destination')
    if parent == source or source in parent.parents:
        raise ValueError('destination must be outside source tree')
    if os.path.lexists(destination):
        raise FileExistsError(destination)
    if not selected:
        raise ValueError('no selected conversion inputs')
    for name in selected:
        p = Path(name)
        if p.is_absolute() or '..' in p.parts or not p.parts:
            raise ValueError('inputs must be relative paths within source')
    # Reject special files and symlinks anywhere, including dependencies.
    for directory, dirs, files in os.walk(source, followlinks=False):
        for name in dirs + files:
            path = Path(directory) / name
            mode = path.lstat().st_mode
            if not (stat.S_ISREG(mode) or stat.S_ISDIR(mode)):
                raise ValueError('symlink or non-regular input rejected: '+str(path))
    stage = Path(tempfile.mkdtemp(prefix='.kimia-stage-', dir=parent))
    try:
        data = stage / 'assets'
        shutil.copytree(source, data)
        args = [str(binary), '--quiet']
        for name in selected:
            p = data / name
            if not p.is_file() or p.is_symlink():
                raise ValueError('missing or invalid input: '+name)
            args.append(str(p))
        result = subprocess.run(args, text=True, capture_output=True)
        if result.returncode:
            raise RuntimeError('KIMIA conversion/decode failed: '+result.stderr.strip())
        entries = []
        for path in sorted(data.rglob('*')):
            if path.is_symlink() or (not path.is_dir() and not path.is_file()):
                raise RuntimeError('unexpected output type: '+str(path))
            if path.is_file():
                entries.append({'path':str(path.relative_to(stage)), 'bytes':path.stat().st_size,
                                'sha256':hashlib.sha256(path.read_bytes()).hexdigest()})
        (stage/'manifest.json').write_text(json.dumps({'experimental':True,'inputs':selected,'files':entries},indent=2)+'\n')
        # Directory rename is a single visibility point, with no-clobber.
        no_replace(stage, destination)
    finally:
        if stage.exists(): shutil.rmtree(stage)
    return destination


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source',required=True)
    parser.add_argument('--destination',required=True)
    parser.add_argument('--binary',required=True)
    parser.add_argument('inputs',nargs='+')
    a=parser.parse_args()
    try:
        print('Published:',package(a.source,a.destination,a.binary,a.inputs))
    except (OSError,ValueError,RuntimeError) as e:
        parser.exit(1,'ERROR: '+str(e)+'\n')

if __name__=='__main__': main()
