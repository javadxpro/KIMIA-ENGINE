#!/usr/bin/env python3
"""Mutates a fresh disposable armor fixture; never run against a shared game."""
import os
import re
import time
import urllib.error
import urllib.request

base = os.environ.get('BATTLEGROUND_TEST_URL')
if not base:
    raise SystemExit('Set BATTLEGROUND_TEST_URL to a fresh disposable server')


def get(path):
    with urllib.request.urlopen(base + path, timeout=20) as response:
        return response.read()


def stats():
    text = get('/stats').decode()
    match = re.search(r'HP (\d+).*ARMOR (\d+)', text)
    assert match and 'zone 5m OUTSIDE' in text, text
    return tuple(map(int, match.groups()))


assert get('/frame.jpg').startswith(b'\xff\xd8')
try:
    get('/api/rack')
    raise AssertionError('preview exposes editor API')
except urllib.error.HTTPError as error:
    assert error.code == 404
hp_before, armor_before = stats()
assert hp_before > 0 and armor_before == 50, (hp_before, armor_before)
time.sleep(1.6)
hp_after, armor_after = stats()
assert 0 < hp_after < hp_before and armor_after == 50, (hp_before, hp_after, armor_after)
print('Armor HTTP integration passed: proximity pickup, HUD, zone bypass, JPEG and editor isolation.')
