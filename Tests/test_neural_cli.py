"""Native published game: model loading, safe mode switch and failure cases."""
import argparse
import json
from pathlib import Path
import socket
import subprocess
import tempfile
import time
import unittest
import urllib.error
import urllib.request

ROOT = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser()
parser.add_argument('--binary', default=str(ROOT / 'build/bin/kimia_world'))
args, remaining = parser.parse_known_args()
BINARY = Path(args.binary).absolute()
if not BINARY.is_file() and BINARY.with_suffix('.exe').is_file():
    BINARY = BINARY.with_suffix('.exe')


@unittest.skipUnless(BINARY.is_file(), 'native world app not built')
class NeuralCliTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.model = self.root / 'model.kpolicy'
        self.model.write_text('KIMIA_NEURAL_POLICY 1 12 12 3\n' + '0\n' * 195)
        self.world = ROOT / 'Worlds/street_iran.kimia'
        self.extra = []
        self.alternate = self.root / 'alternate.kpolicy'
        self.alternate.write_text('KIMIA_NEURAL_POLICY 2 12 12 3\n' + '0\n' * 390)

    def invoke(self, *args):
        return subprocess.run([str(BINARY), '--play', str(self.world), '--assets', str(ROOT),
                               *map(str, args)], cwd=ROOT, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                              text=True, timeout=30)

    def test_missing_and_invalid_model_fail_closed(self):
        self.assertNotEqual(self.invoke('--ai', 'neural').returncode, 0)
        self.assertNotEqual(self.invoke('--ai-predictive-pass').returncode, 0)
        self.assertNotEqual(self.invoke('--ai-model', self.model, '--ai-predictive-pass',
                                        '--broker', '127.0.0.1:18893').returncode, 0)
        self.assertNotEqual(self.invoke('--ai', 'garbage').returncode, 0)
        self.assertNotEqual(self.invoke('--ai-model', self.root / 'missing').returncode, 0)
        self.assertNotEqual(self.invoke('--ai-model', self.model, '--ai', 'neural',
                                        '--broker', '127.0.0.1:18893').returncode, 0)
        self.assertNotEqual(self.invoke('--ai-alt-model', self.alternate).returncode, 0)
        self.alternate.write_text('broken alternate')
        self.assertNotEqual(self.invoke('--ai-model', self.model, '--ai-alt-model', self.alternate).returncode, 0)
        self.model.write_text('broken model')
        self.assertNotEqual(self.invoke('--ai-model', self.model, '--ai', 'neural').returncode, 0)

    def test_v2_position_capability_in_published_game(self):
        self.model.write_text('KIMIA_NEURAL_POLICY 2 12 12 3\n' + '0\n' * 390)
        self.test_published_game_can_switch_without_exposing_editor()

    def test_network_room_blocks_model_and_neural_switches(self):
        broker = BINARY.parent / ('kimia_broker.exe' if BINARY.suffix == '.exe' else 'kimia_broker')
        if not broker.is_file():
            self.skipTest('broker not built')
        def free_port():
            with socket.socket() as probe:
                probe.bind(('127.0.0.1', 0))
                return probe.getsockname()[1]
        broker_port = free_port()
        process = subprocess.Popen([str(broker), '--port', str(broker_port), '--bind', '127.0.0.1'],
                                   cwd=ROOT, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        def stop(child):
            child.terminate()
            try:
                child.wait(timeout=10)
            except subprocess.TimeoutExpired:
                child.kill()
                child.wait(timeout=10)
        self.addCleanup(stop, process)
        deadline = time.monotonic() + 15
        while True:
            try:
                with socket.create_connection(('127.0.0.1', broker_port), timeout=1):
                    break
            except OSError:
                if process.poll() is not None or time.monotonic() > deadline:
                    self.fail('broker did not start')
                time.sleep(0.05)
        port = free_port()
        server = subprocess.Popen([str(BINARY), '--play', str(self.world), '--assets', str(ROOT),
                                   '--ai-model', str(self.model), '--ai-alt-model', str(self.alternate),
                                   '--broker', '127.0.0.1:' + str(broker_port), '--port', str(port),
                                   '--width', '64', '--height', '64', '--fps', '5', '--no-intro'],
                                  cwd=ROOT, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        self.addCleanup(stop, server)
        base = 'http://127.0.0.1:' + str(port)
        def request(path, method='GET'):
            with urllib.request.urlopen(urllib.request.Request(base + path, method=method), timeout=3) as response:
                return json.loads(response.read())
        deadline = time.monotonic() + 20
        while True:
            try:
                state = request('/api/game/ai')
                break
            except (OSError, urllib.error.URLError):
                if server.poll() is not None or time.monotonic() > deadline:
                    self.fail('network game server did not start')
                time.sleep(0.05)
        self.assertTrue(state['network'])
        self.assertTrue(state['alternateLoaded'])
        self.assertEqual(state['selectedModel'], 'primary')
        self.assertFalse(request('/api/game/ai/model?model=alternate', 'POST')['ok'])
        self.assertFalse(request('/api/game/ai/set?mode=neural', 'POST')['ok'])
        state = request('/api/game/ai')
        self.assertEqual(state['mode'], 'code')
        self.assertEqual(state['selectedModel'], 'primary')

    def test_experimental_pass_filter_is_opt_in_and_reported(self):
        self.extra = ['--ai-predictive-pass']
        self.test_published_game_can_switch_without_exposing_editor()

    def test_both_preloaded_models_can_switch_without_path_access(self):
        self.extra = ['--ai-alt-model', str(self.alternate)]
        self.test_published_game_can_switch_without_exposing_editor()

    def test_published_game_can_switch_without_exposing_editor(self):
        with socket.socket() as probe:
            probe.bind(('127.0.0.1', 0))
            port = probe.getsockname()[1]
        process = subprocess.Popen([str(BINARY), '--play', str(self.world), '--assets', str(ROOT),
                                    '--ai-model', str(self.model), '--port', str(port), '--no-intro',
                                    '--width', '64', '--height', '64', '--fps', '5', *self.extra],
                                   cwd=ROOT, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        def stop():
            process.terminate()
            try:
                process.wait(timeout=10)
            except subprocess.TimeoutExpired:
                process.kill()
                process.wait(timeout=10)
        self.addCleanup(stop)
        base = 'http://127.0.0.1:' + str(port)
        def get(path, method='GET', headers=None):
            try:
                with urllib.request.urlopen(urllib.request.Request(base + path, method=method, headers=headers or {}), timeout=3) as response:
                    return response.status, response.read().decode()
            except urllib.error.HTTPError as error:
                return error.code, error.read().decode()
        deadline = time.monotonic() + 20
        while True:
            try:
                status, body = get('/api/game/ai')
                if status == 200:
                    break
            except (OSError, urllib.error.URLError):
                pass
            if process.poll() is not None or time.monotonic() > deadline:
                self.fail('game server did not start')
            time.sleep(0.05)
        self.assertEqual(json.loads(body)['mode'], 'code')
        self.assertTrue(json.loads(body)['modelLoaded'])
        self.assertEqual(json.loads(body)['predictivePassConfigured'], '--ai-predictive-pass' in self.extra)
        self.assertEqual(json.loads(body)['positionModelLoaded'],
                         self.model.read_text().startswith('KIMIA_NEURAL_POLICY 2 '))
        self.assertEqual(get('/api/game/ai/set?mode=neural')[0], 405)
        self.assertEqual(json.loads(get('/api/game/ai/set?mode=neural', 'POST')[1])['mode'], 'neural')
        self.assertEqual(json.loads(get('/api/game/ai')[1])['mode'], 'neural')
        self.assertEqual(json.loads(get('/api/game/ai/set?mode=code', 'POST')[1])['mode'], 'code')
        self.assertFalse(json.loads(get('/api/ai')[1])['ok'])
        state = json.loads(get('/api/game/ai')[1])
        self.assertEqual(state['alternateLoaded'], '--ai-alt-model' in self.extra)
        self.assertEqual(state['selectedModel'], 'primary')
        self.assertEqual(get('/api/game/ai/model?model=alternate')[0], 405)
        self.assertEqual(get('/api/game/ai/model?model=alternate', 'POST',
                             {'Origin': 'https://attacker.invalid'})[0], 403)
        for forbidden in ['../../secret', 'missing', '', 'alternate%2F..']:
            self.assertFalse(json.loads(get('/api/game/ai/model?model=' + forbidden, 'POST')[1])['ok'])
        self.assertEqual(json.loads(get('/api/game/ai')[1])['selectedModel'], 'primary')
        if '--ai-alt-model' in self.extra:
            # The server must use only its validated in-memory policies, not
            # reopen a file that may have changed after startup.
            self.alternate.unlink()
            result = json.loads(get('/api/game/ai/model?model=alternate', 'POST')[1])
            self.assertEqual(result['selectedModel'], 'alternate')
            self.assertTrue(result['positionModelLoaded'])
            self.assertEqual(result['mode'], 'code')
            self.assertEqual(json.loads(get('/api/game/ai/set?mode=neural', 'POST')[1])['mode'], 'neural')
            result = json.loads(get('/api/game/ai/model?model=primary', 'POST')[1])
            self.assertEqual(result['selectedModel'], 'primary')
            self.assertEqual(result['mode'], 'neural')
            self.assertEqual(result['positionModelLoaded'], self.model.read_text().startswith('KIMIA_NEURAL_POLICY 2 '))
        else:
            self.assertFalse(json.loads(get('/api/game/ai/model?model=alternate', 'POST')[1])['ok'])


if __name__ == '__main__':
    unittest.main(argv=[__file__, *remaining])
