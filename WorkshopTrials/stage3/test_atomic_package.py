#!/usr/bin/env python3
"""Independent tests of the experimental directory package wrapper."""
import argparse, hashlib, os, subprocess, tempfile, unittest, wave
from pathlib import Path
from unittest import mock
import atomic_package as ap

p=argparse.ArgumentParser(); p.add_argument('--binary',required=True); a,rest=p.parse_known_args()
BINARY=Path(a.binary).resolve()

class PackageTests(unittest.TestCase):
    def setUp(self):
        self.tmp=tempfile.TemporaryDirectory(); self.addCleanup(self.tmp.cleanup)
        self.root=Path(self.tmp.name); self.src=self.root/'src'; self.src.mkdir(); self.dest=self.root/'out'
        with wave.open(str(self.src/'good.wav'),'wb') as f:
            f.setparams((1,2,22050,0,'NONE','not compressed')); f.writeframes(b'\0\0'*100)
        self.original=hashlib.sha256((self.src/'good.wav').read_bytes()).hexdigest()
    def assert_clean(self):
        self.assertFalse(self.dest.exists())
        self.assertFalse(list(self.root.glob('.kimia-stage-*')))
        self.assertEqual(self.original,hashlib.sha256((self.src/'good.wav').read_bytes()).hexdigest())
    def test_success_and_repeat(self):
        ap.package(self.src,self.dest,BINARY,['good.wav'])
        self.assertTrue((self.dest/'assets/good.kimi.wav').is_file())
        before=(self.dest/'manifest.json').read_bytes()
        with self.assertRaises(FileExistsError): ap.package(self.src,self.dest,BINARY,['good.wav'])
        self.assertEqual(before,(self.dest/'manifest.json').read_bytes())
    def test_invalid_content_cleanup(self):
        (self.src/'bad.png').write_bytes(b'not a PNG')
        with self.assertRaises(RuntimeError): ap.package(self.src,self.dest,BINARY,['good.wav','bad.png'])
        self.assert_clean()
    def test_symlink_or_outside_rejected(self):
        (self.src/'link.wav').symlink_to(self.src/'good.wav')
        with self.assertRaises(ValueError): ap.package(self.src,self.dest,BINARY,['good.wav'])
        self.assert_clean()
        (self.src/'link.wav').unlink()
        with self.assertRaises(ValueError): ap.package(self.src,self.dest,BINARY,['../good.wav'])
        self.assert_clean()
    def test_publish_error_cleanup(self):
        with mock.patch.object(ap,'no_replace',side_effect=OSError('simulated failure')):
            with self.assertRaises(OSError): ap.package(self.src,self.dest,BINARY,['good.wav'])
        self.assert_clean()
    def test_race_no_clobber(self):
        script=Path(ap.__file__).resolve()
        cmd=['python3',str(script),'--source',str(self.src),'--destination',str(self.dest),'--binary',str(BINARY),'good.wav']
        ps=[subprocess.Popen(cmd,stdout=subprocess.PIPE,stderr=subprocess.PIPE) for _ in range(2)]
        results=[p.communicate() or p.returncode for p in ps]
        self.assertEqual(sorted(p.returncode for p in ps),[0,1],str(results))
        self.assertTrue((self.dest/'manifest.json').is_file())
        self.assertFalse(list(self.root.glob('.kimia-stage-*')))
        self.assertEqual(self.original,hashlib.sha256((self.src/'good.wav').read_bytes()).hexdigest())

if __name__=='__main__': unittest.main(argv=[__file__,*rest])
