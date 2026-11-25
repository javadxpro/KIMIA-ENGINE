"""Contract tests for the optional native frame benchmark (no timing thresholds)."""
import argparse
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser()
parser.add_argument('--binary', default=str(ROOT / 'build/bin/kimia_bench_frame'))
args, remaining = parser.parse_known_args()
BINARY = Path(args.binary).absolute()
if not BINARY.is_file() and BINARY.with_suffix('.exe').is_file():
    BINARY = BINARY.with_suffix('.exe')


@unittest.skipUnless(BINARY.is_file(), 'frame benchmark not built')
class FrameBenchTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        (self.root / 'media').mkdir()
        shutil.copy2(ROOT / 'Tests/assets/skinned_materials.fbx', self.root / 'media/skin.fbx')
        self.world = self.root / 'game.kimia'
        self.world.write_text('''# KIMIA scene v1
# profile name street
# profile team 3
# profile ai 0.5
e "Ground" mesh plane pos 0 0 0 scale 12 1 12
e "Ball" mesh sphere pos 0 0.15 0 scale 0.3 0.3 0.3
e "Player" mesh cube pos 0 0.5 4 scale 1 1 1 meshfile "media/skin.fbx" anim "Idle" "idle" loop 1 anim "Stride" "walk" loop 1 anim "Stride" "run" loop 1
e "Squad" mesh cube pos 0 0 0 scale 1 1 1 meshfile "media/skin.fbx" anim "Idle" "idle" loop 1 anim "Stride" "walk" loop 1 anim "Stride" "run" loop 1
''', encoding='utf-8')

    def run_bench(self, *args):
        return subprocess.run([str(BINARY), *map(str, args)], cwd=ROOT, text=True,
                              stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=60)

    def test_published_play_uses_selected_root_and_poses_characters(self):
        result = self.run_bench(self.world, 64, 64, 6, 50, '--play', '--move', '--assets', self.root)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn('mode: published match', result.stdout)
        self.assertIn('movement=forward', result.stdout)
        self.assertIn('6 posed characters', result.stdout)
        self.assertRegex(result.stdout, r'last measured image FNV-1a: [0-9a-f]{16}')
        self.assertRegex(result.stdout, r'measured image sequence checksum \(folded FNV-1a frame hashes\): [0-9a-f]{16}')
        repeat = self.run_bench(self.world, 64, 64, 6, 50, '--play', '--move', '--assets', self.root)
        self.assertEqual(repeat.returncode, 0, repeat.stdout + repeat.stderr)
        pattern = r'measured image sequence checksum \(folded FNV-1a frame hashes\): ([0-9a-f]{16})'
        self.assertEqual(re.search(pattern, result.stdout).group(1), re.search(pattern, repeat.stdout).group(1))
        self.assertIn('0 missing paths, 0 failed model paths', result.stdout)
        self.assertRegex(result.stdout, r'scene build\s+[0-9.]+')

    def test_old_positional_invocation_still_measures_editor(self):
        result = self.run_bench(self.world, 64, 64, 6, 50, '--assets', self.root)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn('mode: editor', result.stdout)
        self.assertIn('0 posed characters', result.stdout)

    def test_bad_arguments_and_missing_world_fail(self):
        for extra in [('--move',), ('--assets',), ('--assets', '--play'), ('--unknown',), (self.world, 'invalid'),
                      (self.world, '8192'), ('does-not-exist.kimia',)]:
            result = self.run_bench(*extra)
            self.assertNotEqual(result.returncode, 0, extra)
        self.assertEqual(self.run_bench('--help').returncode, 0)


if __name__ == '__main__':
    unittest.main(argv=[__file__, *remaining])
