#!/usr/bin/env python3
"""Exercise a disposable battleground preview (never a shared live game).

Use an AI-disabled copy of Worlds/battleground_prototype.kimia so the test
can fire and reload without bot interference. The inputs mutate the match.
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


html = get('/').decode()
assert "'f':'h:f'" in html and 'Q/E aim' in html
assert get('/frame.jpg').startswith(b'\xff\xd8')
initial = get('/stats').decode()
assert 'alive 2-2' in initial and 'AMMO 30/30' in initial, initial
try:
    get('/api/rack')
    raise AssertionError('preview exposes editor API')
except urllib.error.HTTPError as error:
    assert error.code == 404
post('key=f&down=1')
time.sleep(0.45)
post('key=f&down=0')
time.sleep(0.2)
fired = get('/stats').decode()
match = re.search(r'AMMO (\d+)/30', fired)
assert match and int(match.group(1)) < 30, fired
post('tap=r')
time.sleep(2.3)
assert 'AMMO 30/30' in get('/stats').decode()
print('Battleground HTTP integration passed: published page, JPEG, controls, fire, reload, editor route isolation.')
