#!/usr/bin/env python3
"""Fire and move in a FRESH disposable drop-test game; never use a shared game."""
import os
import re
import time
import urllib.request

base = os.environ.get('BATTLEGROUND_TEST_URL')
if not base:
    raise SystemExit('Set BATTLEGROUND_TEST_URL to a fresh disposable server')


def get(path):
    with urllib.request.urlopen(base + path, timeout=20) as response:
        return response.read()


def post(query):
    request = urllib.request.Request(base + '/input?' + query, data=b'', method='POST')
    with urllib.request.urlopen(request, timeout=20) as response:
        assert response.status == 200


def stats():
    text = get('/stats').decode()
    reserve = re.search(r'RESERVE (\d+)', text)
    alive = re.search(r'alive (\d+)-(\d+)', text)
    assert reserve and alive, text
    return int(reserve.group(1)), int(alive.group(1)), int(alive.group(2))


def wait_for(predicate, seconds=8):
    deadline = time.monotonic() + seconds
    last = None
    while time.monotonic() < deadline:
        last = stats()
        if predicate(last):
            return last
        time.sleep(0.15)
    raise AssertionError(f'timed out: {last}')


assert get('/frame.jpg').startswith(b'\xff\xd8')
assert stats() == (30, 2, 2)
post('tap=f')
wait_for(lambda x: x[2] == 1)
post('key=up&down=1')
try:
    result = wait_for(lambda x: x[0] == 60)
finally:
    post('key=up&down=0')
assert result == (60, 2, 1), result
assert get('/frame.jpg').startswith(b'\xff\xd8')
print('Drop HTTP integration passed: shot, elimination, proximity looting and HUD.')
