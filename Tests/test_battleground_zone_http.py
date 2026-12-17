#!/usr/bin/env python3
"""Run only against a disposable KIMIA preview with AI disabled and zone 5/5, 2 HP/s."""
import os
import re
import time
import urllib.request

base = os.environ.get('BATTLEGROUND_TEST_URL')
if not base:
    raise SystemExit('Set BATTLEGROUND_TEST_URL to a disposable test server')


def get(path):
    with urllib.request.urlopen(base + path, timeout=20) as response:
        return response.read()


def health(stats):
    match = re.search(r'HP (\d+)', stats)
    assert match, stats
    return int(match.group(1))


first = get('/stats').decode()
assert 'zone 5m OUTSIDE' in first, first
before = health(first)
time.sleep(1.6)
after = get('/stats').decode()
assert 'zone 5m OUTSIDE' in after and health(after) < before, (first, after)
assert get('/frame.jpg').startswith(b'\xff\xd8')
print('Battleground zone HTTP integration passed: live zone, outside warning, damage, JPEG.')
