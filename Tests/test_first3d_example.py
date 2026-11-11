#!/usr/bin/env python3
"""Regression checks of First3DScene, including its real HTTP input path.

The server test uses an ephemeral loopback port and synthetic HTTP input, not
an actual browser, native window, GPU or mobile device.
"""
from __future__ import annotations

import re
import shutil
import socket
import subprocess
import sys
import tempfile
import time
import unittest
from pathlib import Path
from urllib.error import HTTPError, URLError
from urllib.request import Request, urlopen

if len(sys.argv) < 2:
    raise SystemExit("usage: test_first3d_example.py /path/to/kimia_first3d")
BINARY = Path(sys.argv.pop(1)).resolve()
if not BINARY.is_file() and BINARY.with_suffix(".exe").is_file():
    BINARY = BINARY.with_suffix(".exe")
PNG = b"\x89PNG\r\n\x1a\n"
JPEG = b"\xff\xd8\xff"


class First3DExampleTests(unittest.TestCase):
    def test_capture_matches_png_and_jpeg_extensions(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            for name, magic in (("frame.png", PNG), ("frame.jpg", JPEG), ("frame.JPEG", JPEG)):
                target = Path(tmp) / name
                result = subprocess.run([str(BINARY), "--frames", "1", "--capture", str(target)],
                                        capture_output=True, text=True, timeout=30, check=False)
                self.assertEqual(result.returncode, 0, result.stderr)
                self.assertTrue(target.read_bytes().startswith(magic), name)
                self.assertIn("captured", result.stdout)

    def test_invalid_extension_frame_count_and_unwritable_path_fail(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            for args in (("--frames", "1", "--capture", str(root / "x.bmp")),
                         ("--frames", "0", "--capture", str(root / "x.png")),
                         ("--frames", "1", "--capture", str(root / "missing" / "x.png"))):
                result = subprocess.run([str(BINARY), *args], capture_output=True, text=True,
                                        timeout=30, check=False)
                self.assertNotEqual(result.returncode, 0, result.stdout)
                self.assertIn("capture", result.stderr)
            self.assertFalse((root / "x.bmp").exists())
            self.assertFalse((root / "x.png").exists())

    def test_http_input_changes_camera_and_web_capture_is_png(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            capture = Path(tmp) / "web.png"
            with socket.socket() as listener:
                listener.bind(("127.0.0.1", 0))
                port = listener.getsockname()[1]
            process = subprocess.Popen([str(BINARY), "--web", "--port", str(port), "--frames", "1",
                                        "--capture", str(capture)],
                                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            try:
                base = f"http://127.0.0.1:{port}"

                def request(path: str, method: str = "GET") -> bytes:
                    with urlopen(Request(base + path, method=method), timeout=2) as response:
                        return response.read()

                def wait_until(predicate, message: str):
                    deadline = time.monotonic() + 15
                    while time.monotonic() < deadline:
                        self.assertIsNone(process.poll(), "First3DScene exited unexpectedly")
                        try:
                            value = predicate()
                            if value:
                                return value
                        except (URLError, HTTPError, ConnectionError, TimeoutError, OSError):
                            pass
                        time.sleep(0.05)
                    self.fail(message)

                def offset():
                    stats = request("/stats").decode("utf-8")
                    match = re.search(r"orbit_offset (-?\d+\.\d+)", stats)
                    return float(match.group(1)) if match else None

                wait_until(lambda: capture.is_file() and offset() is not None, "server/capture not ready")
                self.assertTrue(capture.read_bytes().startswith(PNG))
                self.assertTrue(request("/frame.jpg").startswith(JPEG))
                page = request("/").decode("utf-8")
                self.assertIn("data-key=\"a\"", page)
                self.assertIn("post('tap=r')", page)
                node = shutil.which("node")
                if node:
                    # Exercise the generated keyboard bridge with a mock window;
                    # the HTTP assertions below independently use the real server.
                    start = page.index("(function(){var held={a:false,d:false};")
                    end = page.index("})();", start) + len("})();")
                    harness = r"""
const vm = require('node:vm');
const assert = require('node:assert/strict');
const listeners = {}, sent = [];
global.window = {addEventListener: (name, fn) => { listeners[name] = fn; }};
global.post = value => sent.push(value);
vm.runInThisContext(require('node:fs').readFileSync(0, 'utf8'));
function key(name, repeat=false) { return {key:name, repeat, preventDefault(){}}; }
listeners.keydown(key('A')); listeners.keydown(key('a', true));
listeners.keyup(key('a')); listeners.keydown(key('d'));
listeners.blur(); listeners.keydown(key('r')); listeners.keydown(key('r', true));
assert.deepEqual(sent, ['key=a&down=1', 'key=a&down=0', 'key=d&down=1',
                        'key=d&down=0', 'tap=r']);
"""
                    js = subprocess.run([node, "-e", harness], input=page[start:end], text=True,
                                        capture_output=True, timeout=10, check=False)
                    self.assertEqual(js.returncode, 0, js.stderr)
                    pad_test = Path(__file__).with_name("WebViewerPadTests.cjs")
                    pads = subprocess.run([node, str(pad_test)], input=page, text=True,
                                          capture_output=True, timeout=10, check=False)
                    self.assertEqual(pads.returncode, 0, pads.stderr)
                else:
                    print("NOTE: keyboard bridge and pad JS not tested (node missing)")
                request("/input?key=a&down=1", "POST")
                wait_until(lambda: (v := offset()) is not None and v < -0.04, "left input did not move camera")
                request("/input?key=a&down=0", "POST")
                request("/input?key=d&down=1", "POST")
                wait_until(lambda: (v := offset()) is not None and v > 0.04, "right input did not move camera")
                request("/input?key=d&down=0", "POST")
                request("/input?tap=r", "POST")
                wait_until(lambda: offset() == 0.0, "reset input did not clear camera adjustment")
                request("/input?lookX=100&lookY=-100", "POST")
                def drag_applied():
                    stats = request("/stats").decode("utf-8")
                    return "orbit_offset 0.600000" in stats and "camera_height 2.400000" in stats
                wait_until(drag_applied, "look input did not change camera")
                request("/input?tap=r", "POST")
                wait_until(lambda: offset() == 0.0 and "camera_height 1.800000" in
                           request("/stats").decode("utf-8"), "reset did not restore camera")
            finally:
                process.terminate()
                try:
                    process.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    process.kill()
                    process.wait(timeout=5)


if __name__ == "__main__":
    unittest.main()
