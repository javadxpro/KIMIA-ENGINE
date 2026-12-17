#!/usr/bin/env python3
"""Regression tests for asset CLI output naming and no-clobber behavior."""
import argparse
import hashlib
import json
import shutil
import subprocess
import tempfile
import unittest
import wave
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser()
parser.add_argument('--binary', required=True)
args, unittest_args = parser.parse_known_args()
BINARY = str(Path(args.binary).resolve())


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


class AssetCliSafety(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)

    def fixture(self, name, dest=None):
        path = self.root / (dest or name)
        shutil.copyfile(ROOT / 'Tests/assets' / name, path)
        return path

    def wav(self, name):
        path = self.root / name
        with wave.open(str(path), 'wb') as f:
            f.setparams((1, 2, 22050, 0, 'NONE', 'not compressed'))
            f.writeframes(b'\x00\x00' * 100)
        return path

    def run_cli(self, *args, ok=True):
        result = subprocess.run([BINARY, *map(str, args)], capture_output=True, text=True)
        self.assertEqual(result.returncode, 0 if ok else 1, result.stdout + result.stderr)
        return result

    def test_batch_collisions_and_repeat(self):
        a = self.wav('tone.wav')
        b = self.fixture('tone.flac')
        before = [digest(a), digest(b)]
        self.run_cli(a, b)
        for name in ('tone.wav.kimi.wav', 'tone.flac.kimi.wav',
                     'tone.wav.kimiaaudio', 'tone.flac.kimiaaudio'):
            self.assertTrue((self.root / name).is_file(), name)
        outputs = {p.name: digest(p) for p in self.root.iterdir() if p not in (a, b)}
        self.run_cli(a, b, ok=False)
        self.assertEqual(outputs, {p.name: digest(p) for p in self.root.iterdir() if p not in (a, b)})
        self.assertEqual(before, [digest(a), digest(b)])

    def test_existing_output_and_dangling_symlink(self):
        a = self.wav('a.wav')
        out = self.root / 'a.kimiaaudio'
        out.write_bytes(b'do not overwrite')
        self.run_cli(a, ok=False)
        self.assertEqual(out.read_bytes(), b'do not overwrite')
        self.assertFalse((self.root / 'a.kimi.wav').exists())
        out.unlink()
        out.symlink_to(self.root / 'missing')
        self.run_cli(a, ok=False)
        self.assertTrue(out.is_symlink())
        self.assertFalse((self.root / 'missing').exists())

    def test_aliases_and_duplicate_input(self):
        a = self.wav('a.wav')
        alias = self.root / 'alias.wav'
        alias.symlink_to(a)
        self.run_cli(a, alias, ok=False)
        hard = self.root / 'hard.wav'
        hard.hardlink_to(a)
        self.run_cli(a, hard, ok=False)
        self.assertEqual(sorted(p.name for p in self.root.iterdir()), ['a.wav', 'alias.wav', 'hard.wav'])
        alias.unlink()
        hard.unlink()
        # Existing symlink output pointing to an input must not be followed.
        (self.root / 'a.kimi.wav').symlink_to(a)
        before = digest(a)
        self.run_cli(a, ok=False)
        self.assertEqual(digest(a), before)

    def test_aliased_parent_and_input_named_like_output(self):
        directory = self.root / 'real'
        directory.mkdir()
        alias = self.root / 'linked'
        alias.symlink_to(directory, target_is_directory=True)
        wav = self.wav('tone.wav')
        wav.rename(directory / 'tone.wav')
        flac = self.fixture('tone.flac')
        flac.rename(directory / 'tone.flac')
        self.run_cli(directory / 'tone.wav', alias / 'tone.flac')
        self.assertTrue((directory / 'tone.wav.kimi.wav').is_file())
        self.assertTrue((directory / 'tone.flac.kimi.wav').is_file())
        # An output already occupied by another input is rejected, unchanged.
        a = self.wav('sample.wav')
        b = self.wav('sample.kimi.wav')
        before = [digest(a), digest(b)]
        self.run_cli(a, b, ok=False)
        self.assertEqual(before, [digest(a), digest(b)])
        self.assertFalse((self.root / 'sample.kimiaaudio').exists())

    def test_invalid_later_input_does_not_publish_earlier(self):
        a = self.wav('good.wav')
        invalid = self.root / 'bad.png'
        invalid.write_bytes(b'invalid')
        self.run_cli(a, invalid, ok=False)
        self.assertEqual(sorted(p.name for p in self.root.iterdir()), ['bad.png', 'good.wav'])

    def test_previous_formats_and_skeleton(self):
        # All inputs are copies: FBX may extract embedded textures beside itself.
        obj = self.fixture('crate.obj', 'model.OBJ')
        self.fixture('crate.mtl')
        png = self.fixture('crate_skin.png')
        flac = self.fixture('tone.flac')
        mp3 = self.fixture('440hz.mp3')
        ogg = self.fixture('sfx.ogg')
        fbx = self.fixture('skinned_bar.fbx')
        wav = self.wav('plain.wav')
        self.run_cli(obj, png, flac, mp3, ogg, fbx, wav)
        for name in ('model.kimiamesh', 'crate_skin.kimi.png', 'crate_skin.kimi.jpg',
                     'crate_skin.kimiimage', 'tone.kimi.wav', '440hz.kimiaaudio',
                     'sfx.kimiaaudio', 'skinned_bar.kimiamesh', 'plain.kimi.wav'):
            self.assertTrue((self.root / name).is_file(), name)
        json_file = self.root / 'skeleton.json'
        self.run_cli('--skeleton', fbx, json_file)
        self.assertIn('bones', json.loads(json_file.read_text()))
        before = digest(json_file)
        self.run_cli('--skeleton', fbx, json_file, ok=False)
        self.assertEqual(digest(json_file), before)

    def test_image_collision(self):
        a = self.fixture('crate_skin.png', 'tile.png')
        # Convert the fixture once to obtain a valid JPEG, in another directory.
        other = self.root / 'other'
        other.mkdir()
        shutil.copyfile(a, other / 'one.png')
        self.run_cli(other / 'one.png')
        b = self.root / 'tile.jpg'
        shutil.copyfile(other / 'one.kimi.jpg', b)
        self.run_cli(a, b)
        for name in ('tile.png.kimi.png', 'tile.jpg.kimi.jpg', 'tile.png.kimiimage', 'tile.jpg.kimiimage'):
            self.assertTrue((self.root / name).is_file(), name)


if __name__ == '__main__':
    unittest.main(argv=[__file__, *unittest_args])
