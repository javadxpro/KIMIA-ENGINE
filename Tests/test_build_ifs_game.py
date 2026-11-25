import hashlib
import importlib.util
import json
from pathlib import Path
import shlex
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('ifs_game', ROOT / 'Tools/build_ifs_game.py')
game = importlib.util.module_from_spec(spec)
spec.loader.exec_module(game)


class FullIFSGameTests(unittest.TestCase):
    def test_recipe_references_only_files_in_the_full_pinned_pack_or_derived_geometry(self):
        manifest = json.loads((ROOT / 'Tools/ifs_source_manifest.json').read_text())
        files = {'IFS-source/' + f['path'] for f in manifest['files']}
        refs = set()
        for line in game.world_text().splitlines():
            for token in shlex.split(line, comments=True):
                if token.startswith('IFS-source/'):
                    refs.add(token)
        self.assertGreater(len(refs), 25)
        self.assertFalse(refs - files, refs - files)
        self.assertEqual(len(manifest['files']), 438)
        self.assertIn('# profile team 6', game.world_text())
        self.assertIn('# env asphalt', game.world_text())

    def test_all_twelve_character_models_are_bound_not_just_one_demo_skin(self):
        text = game.world_text()
        for team in ['team-A', 'team-B']:
            self.assertEqual(text.count('/characters/' + team + '/'), 6)
        self.assertEqual(text.count(' meshfile "IFS-source/assets/models/characters/'), 12)

    def test_hash_verification_rejects_same_size_corruption(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            (root / 'file').write_bytes(b'abc')
            manifest = {'files': [{'path': 'file', 'size': 3,
                                   'git_blob_sha1': hashlib.sha1(b'blob 3\0abc').hexdigest()}]}
            self.assertEqual(len(game.verify(root, manifest)), 1)
            (root / 'file').write_bytes(b'xyz')
            with self.assertRaises(ValueError):
                game.verify(root, manifest)

    def test_normalization_preserves_original_and_uvs(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            original = 'mtllib absent.mtl\nv 10 -2 0\nv 20 8 0\nv 10 -2 10\nvt 0 0\nf 1/1 2/1 3/1\n'
            source = root / 'source.obj'
            source.write_text(original)
            game.normalize_obj(source, root / 'out.obj', 4)
            self.assertEqual(source.read_text(), original)
            text = (root / 'out.obj').read_text()
            self.assertIn('v -2 0 -2', text)
            self.assertIn('vt 0 0', text)
            self.assertNotIn('absent.mtl', text)

    def test_launcher_passes_music_directory_and_quotes_binary(self):
        launcher = game.launcher_text('kimia world')
        self.assertIn("'./bin/kimia world'", launcher)
        self.assertIn('--music-dir IFS-source/assets/musics', launcher)
        self.assertIn('--ai-model models/ifs-neural-v1.kpolicy', launcher)
        self.assertIn('--ai-alt-model models/ifs-neural-position-v2.kpolicy', launcher)
        self.assertIn('"$@"', launcher)

    def test_assembly_includes_both_models_without_changing_default(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            binary = root / 'kimia_world'
            binary.write_bytes(b'test executable')
            output = root / 'game'
            source = root / 'source'
            source.mkdir()
            (source / 'dummy').write_bytes(b'x')
            files = [{'path': 'dummy', 'size': 1, 'git_blob_sha1': 'unused'}]
            # Pack validation and geometry have separate tests; avoid a 1 GB
            # fixture here while exercising the real staging/copy/launcher path.
            with patch.object(game, 'verify', return_value=files), patch.object(game, 'normalize_obj'):
                game.assemble(source, output, binary)
            models = ROOT / 'Games/street_iran_full/models'
            for name in ('ifs-neural-v1.kpolicy', 'ifs-neural-position-v2.kpolicy',
                         'ifs-neural-position-v2-training.log', 'ifs-neural-position-v2-evaluation.log',
                         'ifs-neural-position-v1-comparison.log', 'ifs-neural-v1-pass-proximity.log',
                         'ifs-neural-v2-pass-proximity.log'):
                self.assertEqual((output / 'models' / name).read_bytes(), (models / name).read_bytes())
            launcher = (output / 'play.sh').read_text()
            self.assertIn('--ai-model models/ifs-neural-v1.kpolicy', launcher)
            self.assertIn('--ai-alt-model models/ifs-neural-position-v2.kpolicy', launcher)
            self.assertIn('"$@"', launcher)  # explicit model can override default

    def test_zero_width_mesh_is_rejected(self):
        with tempfile.TemporaryDirectory() as folder:
            source = Path(folder) / 'source.obj'
            source.write_text('v 1 0 0\nv 1 2 0\n')
            with self.assertRaises(ValueError):
                game.normalize_obj(source, Path(folder) / 'out.obj', 4)


if __name__ == '__main__':
    unittest.main()
