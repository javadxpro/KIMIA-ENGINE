#!/usr/bin/env python3
"""Regression checks for the experimental importer (requires built probes)."""
import argparse,re,subprocess,unittest
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('--modified',required=True);p.add_argument('--baseline',required=True);p.add_argument('--animation',required=True);a,rest=p.parse_known_args()
HERE=Path(__file__).resolve().parent
MODIFIED=str(Path(a.modified).resolve()); BASELINE=str(Path(a.baseline).resolve()); ANIMATION=str(Path(a.animation).resolve())
def run(binary,filename):
    r=subprocess.run([binary,str(HERE/'fixtures'/filename)],capture_output=True,text=True,check=True)
    match=re.search(r'max_error=([0-9.eE+-]+)',r.stdout)
    if not match: raise AssertionError(r.stdout)
    return float(match.group(1))
class ReferenceTest(unittest.TestCase):
    def test_real_rest_pose_assets(self):
        for name in ('blender_293_half_skinned.fbx','max_transformed.fbx','maya_advanced.fbx','maya_transformed.fbx'):
            with self.subTest(name=name):
                self.assertGreater(run(BASELINE,name),.001)
                self.assertLess(run(MODIFIED,name),1e-8)
    def test_synthetic_and_unchanged_reference(self):
        for name in ('synthetic_bind_root.fbx','synthetic_sausage.fbx'):
            with self.subTest(name=name): self.assertLess(run(MODIFIED,name),1e-8)
    def test_animation_at_30fps(self):
        for name in ('max_transformed.fbx','synthetic_bind_root.fbx','synthetic_sausage.fbx'):
            with self.subTest(name=name): self.assertLess(run(ANIMATION,name),1e-7)
if __name__=='__main__':unittest.main(argv=[__file__,*rest])
