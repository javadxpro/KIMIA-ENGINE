#!/usr/bin/env python3
"""Create a disposable fixture for test_battleground_loot_http.py.

Usage: python3 Tests/make_battleground_loot_http_world.py /tmp/loot-test.kimia
The destination must not already exist; this script never overwrites a world.
"""
import pathlib
import sys

if len(sys.argv) != 2:
    raise SystemExit(__doc__)
root = pathlib.Path(__file__).resolve().parent.parent
source = root / 'Worlds' / 'battleground_loot_prototype.kimia'
world = source.read_text(encoding='utf-8')
for old, new in [('# profile ai 0.45', '# profile ai 0'),
                 ('# profile zone 18 6 20 90 6', '# profile zone 5 5 0 1 2')]:
    if old not in world:
        raise SystemExit('Prototype changed: update the test fixture generator')
    world = world.replace(old, new, 1)
world += 'e "TestAmmo" mesh cube pos 0 0.25 14 scale 0.5 0.5 0.5 color 1 1 0 tag "pickup_ammo"\n'
world += 'e "TestKit" mesh cube pos 0 0.25 14 scale 0.5 0.5 0.5 color 1 0 0 tag "pickup_medkit"\n'
with open(sys.argv[1], 'x', encoding='utf-8') as output:
    output.write(world)
