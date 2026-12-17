#!/usr/bin/env python3
"""Exercise a *disposable* running architecture project over its real HTTP API.

ARCHITECTURE_TEST_URL=http://127.0.0.1:3001 python3 Tests/test_architecture_http.py
This test creates objects and overwrites the server's configured project file.
"""
import json
import math
import os
import time
import urllib.parse
import urllib.request

BASE = os.environ.get('ARCHITECTURE_TEST_URL')
if not BASE:
    raise SystemExit('Set ARCHITECTURE_TEST_URL to a disposable test server')


def api(path, expect=True, **params):
    url = BASE + '/api/' + path + '?' + urllib.parse.urlencode(params)
    with urllib.request.urlopen(url, timeout=90) as response:
        data = json.load(response)
    assert data['ok'] is expect, (path, data)
    return data


def objects():
    return api('rack')['items']


def props(name):
    return api('dossier', name=name)['dossier']


n = len(objects())
common = dict(x1=0, z1=0, x2=6, z2=0, base=-1, height=3, thickness=.2)
api('architecture/opening', expect=False, **common, openingWidth=8, openingHeight=2, sill=0, offset=3)
assert len(objects()) == n
wall = api('architecture/opening', **common, openingWidth=2, openingHeight=1.5, sill=1, offset=3)
assert len(wall['names']) == 4
left, right, lower, upper = [props(name) for name in wall['names']]
assert left['position'] == [1, .5, 0] and right['position'] == [5, .5, 0]
assert lower['position'] == [3, -.5, 0] and upper['position'] == [3, 1.75, 0]
curve = api('architecture/curve', **common, cx=3, cz=2, segments=8)
assert len(curve['names']) == 8
stairs = api('architecture/stairs', x1=0, z1=0, x2=4, z2=4, base=-1, rise=2, width=1.2, steps=4)
assert len(stairs['names']) == 4 and stairs['group'].startswith('architecture_group_')
assert len(api('architecture/group', group=stairs['group'])['names']) == 4
first, last = props(stairs['names'][0]), props(stairs['names'][-1])
assert math.isclose(first['scale'][0], math.sqrt(2), abs_tol=1e-6)
assert first['scale'][1] == .5 and last['scale'][1] == 2
name = stairs['names'][-1]
p = props(name)
values = dict(name=name, px=p['position'][0], py=p['position'][1], pz=p['position'][2],
              rx=p['rotation'][0], ry=p['rotation'][1], rz=p['rotation'][2],
              sx=p['scale'][0], sy=p['scale'][1], sz=p['scale'][2],
              r=.4, g=.3, b=.2, roughness=.15, metallic=.85)
api('architecture/transform', **values)
assert props(name)['metallic'] == .85
before = len(objects())
api('architecture/save')
api('scrap', name=name)
assert len(objects()) == before - 1
api('architecture/load')
assert len(objects()) == before and props(name)['metallic'] == .85
assert len(api('architecture/group', group=stairs['group'])['names']) == 4
api('architecture/group-move', group=stairs['group'], dx=2, dy=1, dz=-3)
assert math.isclose(props(name)['position'][0], last['position'][0]+2, abs_tol=1e-6)
api('architecture/group-delete', group=stairs['group'])
assert len(objects()) == before-4
before -= 4
start = time.monotonic()
large = api('architecture/curve', **common, cx=3, cz=2, segments=128)
assert len(large['names']) == 128
api('architecture/curve', expect=False, **common, cx=3, cz=2, segments=129)
assert len(objects()) == before + 128
print(f'Architecture HTTP integration passed; 128-segment operation: {time.monotonic() - start:.2f}s.')
