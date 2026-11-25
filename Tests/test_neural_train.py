"""Fast end-to-end tests; no claim that a tiny run produces a good player."""
import argparse
from pathlib import Path
import re
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser()
parser.add_argument('--binary', default=str(ROOT / 'build/bin/kimia_train_football'))
args, remaining = parser.parse_known_args()
BINARY = Path(args.binary).absolute()
if not BINARY.is_file() and BINARY.with_suffix('.exe').is_file():
    BINARY = BINARY.with_suffix('.exe')


@unittest.skipUnless(BINARY.is_file(), 'neural trainer not built')
class NeuralTrainTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)

    def run_tool(self, *args):
        return subprocess.run([str(BINARY), *map(str, args)], cwd=ROOT, text=True,
                              stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=90)

    def test_trains_deterministically_and_never_overwrites(self):
        first, second = self.root / 'one.kpolicy', self.root / 'two.kpolicy'
        common = ('--world', ROOT / 'Worlds/street_iran.kimia', '--assets', ROOT,
                  '--seed', 42, '--seconds', 5, '--episodes', 2, '--epochs', 3,
                  '--generations', 1, '--candidates', 1)
        one = self.run_tool(*common, '--out', first)
        self.assertEqual(one.returncode, 0, one.stdout + one.stderr)
        self.assertIn('self-play generation 1/1', one.stdout)
        self.assertIn('held-out paired fitness', one.stdout)
        loss_before = float(re.search(r'teacher loss before ([0-9.]+)', one.stdout).group(1))
        loss_after = float(re.search(r'teacher epoch 3/3: loss ([0-9.]+)', one.stdout).group(1))
        self.assertLess(loss_after, loss_before)  # training set only, not generalisation
        lines = first.read_text().splitlines()
        self.assertEqual(lines[0], 'KIMIA_NEURAL_POLICY 1 12 12 3')
        self.assertEqual(len(lines) - 1, 195)
        two = self.run_tool(*common, '--out', second)
        self.assertEqual(two.returncode, 0, two.stdout + two.stderr)
        self.assertEqual(first.read_bytes(), second.read_bytes())
        before = first.read_bytes()
        self.assertNotEqual(self.run_tool(*common, '--out', first).returncode, 0)
        self.assertEqual(first.read_bytes(), before)

    def test_frozen_model_evaluation_is_reproducible_and_read_only(self):
        model = ROOT / 'Games/street_iran_full/models/ifs-neural-v1.kpolicy'
        before = model.read_bytes()
        common = ('--world', ROOT / 'Worlds/street_iran.kimia', '--assets', ROOT,
                  '--evaluate', model, '--seed', 12345, '--seeds', 3, '--seconds', 5)
        first = self.run_tool(*common)
        second = self.run_tool(*common)
        self.assertEqual(first.returncode, 0, first.stdout + first.stderr)
        self.assertEqual(first.stdout, second.stdout)
        self.assertIn('evaluation 3 seeds 6 games: wins/draws/losses', first.stdout)
        self.assertIn('sampled decisions', first.stdout)
        self.assertEqual(before, model.read_bytes())
        self.assertNotEqual(self.run_tool(*common, '--out', self.root / 'x').returncode, 0)
        self.assertNotEqual(self.run_tool(*common, '--seed', 4294967295).returncode, 0)
        self.assertNotEqual(self.run_tool('--world', ROOT / 'Worlds/street_iran.kimia',
                                          '--evaluate', self.root / 'missing').returncode, 0)

    def test_position_head_training_preserves_action_weights_and_is_deterministic(self):
        base = ROOT / 'Games/street_iran_full/models/ifs-neural-v1.kpolicy'
        before = base.read_bytes()
        common = ('--world', ROOT / 'Worlds/street_iran.kimia', '--assets', ROOT,
                  '--position-base', base, '--seed', 91, '--seconds', 5,
                  '--generations', 1, '--candidates', 2)
        first, second = self.root / 'position1.kpolicy', self.root / 'position2.kpolicy'
        a = self.run_tool(*common, '--out', first)
        b = self.run_tool(*common, '--out', second)
        self.assertEqual(a.returncode, 0, a.stdout + a.stderr)
        self.assertEqual(b.returncode, 0, b.stdout + b.stderr)
        self.assertIn('position generation 1/1', a.stdout)
        self.assertIn('position held-out paired fitness', a.stdout)
        self.assertEqual(first.read_bytes(), second.read_bytes())
        lines = first.read_text().splitlines()
        self.assertEqual(lines[0], 'KIMIA_NEURAL_POLICY 2 12 12 3')
        self.assertEqual(len(lines) - 1, 390)
        self.assertEqual(lines[1:196], base.read_text().splitlines()[1:])
        self.assertEqual(base.read_bytes(), before)
        eval_args = ('--world', ROOT / 'Worlds/street_iran.kimia', '--assets', ROOT,
                     '--evaluate', first, '--seed', 1000, '--seeds', 2, '--seconds', 5)
        evaluation = self.run_tool(*eval_args)
        self.assertEqual(evaluation.returncode, 0, evaluation.stdout + evaluation.stderr)
        self.assertRegex(evaluation.stdout, r'sampled support positions left/hold/right [0-9]+/[0-9]+/[0-9]+')
        self.assertNotEqual(self.run_tool(*common, '--out', base).returncode, 0)
        self.assertNotEqual(self.run_tool('--world', ROOT / 'Worlds/street_iran.kimia',
                                          '--position-base', self.root / 'missing',
                                          '--out', self.root / 'bad').returncode, 0)
        self.assertNotEqual(self.run_tool(*common, '--out', self.root / 'bad', '--evaluate', base).returncode, 0)

    def test_pass_outcomes_are_actual_traces_and_do_not_change_fitness(self):
        model = ROOT / 'Games/street_iran_full/models/ifs-neural-v1.kpolicy'
        common = ('--world', ROOT / 'Worlds/street_iran.kimia', '--assets', ROOT,
                  '--evaluate', model, '--seed', 12345, '--seeds', 2, '--seconds', 10)
        plain = self.run_tool(*common)
        observed = self.run_tool(*common, '--pass-outcomes')
        self.assertEqual(plain.returncode, 0, plain.stdout + plain.stderr)
        self.assertEqual(observed.returncode, 0, observed.stdout + observed.stderr)
        expected = re.search(r'observed AI passes (\d+): intended-near (\d+) teammate-near (\d+) '
                             r'opponent-near (\d+) expired (\d+) superseded (\d+) '
                             r'goal-reset (\d+) censored (\d+)', observed.stdout)
        self.assertIsNotNone(expected, observed.stdout)
        counts = [int(value) for value in expected.groups()]
        self.assertGreater(counts[0], 0)
        self.assertEqual(counts[0], sum(counts[1:]))
        self.assertIn('do not prove possession or completion', observed.stdout)
        actions = re.search(r'first recorded player action after AI pass (\d+): passer/intended/teammate/opponent '
                            r'(\d+)/(\d+)/(\d+)/(\d+) expired (\d+) goal-reset (\d+) censored (\d+)', observed.stdout)
        self.assertIsNotNone(actions, observed.stdout)
        action_counts = [int(value) for value in actions.groups()]
        self.assertEqual(action_counts[0], counts[0])
        self.assertEqual(action_counts[0], sum(action_counts[1:]))
        for actor, expected_count in zip(('passer', 'intended', 'teammate', 'opponent'), action_counts[1:5]):
            row = re.search(r'action detail ' + actor + r' kinds [^ ]+ ([0-9/]+); age ticks [^ ]+ ([0-9/]+); '
                            r'net displacement m [^ ]+ ([0-9/]+)', observed.stdout)
            self.assertIsNotNone(row, observed.stdout)
            for group in row.groups():
                self.assertEqual(sum(map(int, group.split('/'))), expected_count)
        breakdown = re.search(r'superseding AI pass by intended/teammate/opponent/passer (\d+)/(\d+)/(\d+)/(\d+)', observed.stdout)
        self.assertIsNotNone(breakdown, observed.stdout)
        self.assertEqual(sum(map(int, breakdown.groups())), counts[5])
        clean = '\n'.join(line for line in observed.stdout.splitlines()
                          if not line.startswith(('observed AI passes ', 'superseding AI pass ', 'same passer: ', 'first recorded player action ', 'action detail ', 'Proximity, next pass '))) + '\n'
        self.assertEqual(clean, plain.stdout)
        self.assertNotEqual(self.run_tool('--world', ROOT / 'Worlds/street_iran.kimia',
                                         '--out', self.root / 'x', '--pass-outcomes').returncode, 0)

    def test_predictive_pass_is_explicit_evaluation_only(self):
        model = ROOT / 'Games/street_iran_full/models/ifs-neural-v1.kpolicy'
        common = ('--world', ROOT / 'Worlds/street_iran.kimia', '--assets', ROOT,
                  '--evaluate', model, '--seed', 99, '--seconds', 3)
        plain = self.run_tool(*common)
        predictive = self.run_tool(*common, '--predictive-pass')
        repeat = self.run_tool(*common, '--predictive-pass')
        self.assertEqual(plain.returncode, 0, plain.stdout + plain.stderr)
        self.assertEqual(predictive.returncode, 0, predictive.stdout + predictive.stderr)
        self.assertNotIn('experimental moving-defender pass filter enabled', plain.stdout)
        self.assertIn('experimental moving-defender pass filter enabled', predictive.stdout)
        self.assertEqual(predictive.stdout, repeat.stdout)
        self.assertNotEqual(self.run_tool('--world', ROOT / 'Worlds/street_iran.kimia', '--assets', ROOT,
                                          '--out', self.root / 'x', '--predictive-pass').returncode, 0)

    def test_invalid_arguments_and_missing_world_fail(self):
        for extra in [(), ('--unknown', 'x'), ('--world', 'missing', '--out', self.root / 'x'),
                      ('--world', 'x', '--out', self.root / 'x', '--seconds', '0'),
                      ('--world', 'x', '--out', self.root / 'x', '--seed', '4294967296')]:
            self.assertNotEqual(self.run_tool(*extra).returncode, 0, extra)
        self.assertEqual(self.run_tool('--help').returncode, 0)


if __name__ == '__main__':
    unittest.main(argv=[__file__, *remaining])
