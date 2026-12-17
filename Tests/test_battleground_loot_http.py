#!/usr/bin/env python3
"""Mutating smoke test: use ONLY a fresh, disposable AI-disabled loot test world.

Place one ammo and one medkit at the player spawn, and set zone to 5/5,
zero wait, one second shrink, 2 HP/s. This is not for shared live sessions.
"""
import os
import re
import time
import urllib.error
import urllib.request

base = os.environ.get('BATTLEGROUND_TEST_URL')
if not base:
    raise SystemExit('Set BATTLEGROUND_TEST_URL to a disposable test server')


def get(path):
    with urllib.request.urlopen(base + path, timeout=20) as response:
        return response.read()


def post(query):
    request = urllib.request.Request(base + '/input?' + query, data=b'', method='POST')
    with urllib.request.urlopen(request, timeout=20) as response:
        assert response.status == 200


def stats():
    text = get('/stats').decode()
    match = re.search(r'HP (\d+)\s+AMMO (\d+)/30\s+RESERVE (\d+)\s+MEDKIT (\d+)', text)
    assert match, text
    return tuple(map(int, match.groups()))


html = get('/').decode()
assert "'h':'t:h'" in html and 'H uses medkit' in html
assert '"h"' in get('/menu').decode()
assert get('/frame.jpg').startswith(b'\xff\xd8')
try:
    get('/api/rack')
    raise AssertionError('preview exposes editor API')
except urllib.error.HTTPError as error:
    assert error.code == 404
deadline = time.monotonic() + 6
hp, magazine, reserve, kits = stats()
while hp == 100 and time.monotonic() < deadline:
    time.sleep(0.2)
    hp, magazine, reserve, kits = stats()
assert 0 < hp < 100 and magazine == 30 and reserve == 60 and kits == 1, (hp, magazine, reserve, kits)
post('tap=h')
time.sleep(0.5)
hp_after, _, _, kits_after = stats()
assert hp_after > hp and kits_after == 0, (hp, hp_after, kits_after)
post('key=f&down=1')
time.sleep(0.5)
post('key=f&down=0')
time.sleep(0.3)
_, fired_magazine, reserve_before, _ = stats()
assert fired_magazine < 30 and reserve_before == 60
post('tap=r')
time.sleep(2.3)
_, magazine_after, reserve_after, _ = stats()
assert magazine_after == 30 and reserve_after == 60 - (30 - fired_magazine), (magazine_after, reserve_after)
print('Loot HTTP integration passed: pickups, HUD, heal, finite reload, controls, JPEG and editor isolation.')
