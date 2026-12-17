#!/usr/bin/env python3
"""Create a fresh disposable armor/zone HTTP test world; never overwrites a file.

Usage: python3 Tests/make_battleground_armor_http_world.py /tmp/armor-test.kimia
"""
import pathlib
import sys

if len(sys.argv) != 2:
    raise SystemExit(__doc__)
root = pathlib.Path(__file__).resolve().parent.parent
world = (root / 'Worlds/battleground_armor_prototype.kimia').read_text(encoding='utf-8')
for old, new in [('# profile ai 0.45', '# profile ai 0'),
                 ('# profile zone 18 6 20 90 6', '# profile zone 5 5 0 1 2')]:
    if old not in world:
        raise SystemExit('Prototype changed: update the test fixture generator')
    world = world.replace(old, new, 1)
world += 'e "TestArmor" mesh cube pos 0 0.25 14 scale 0.5 0.5 0.5 color 0 1 1 tag "pickup_armor"\n'
with open(sys.argv[1], 'x', encoding='utf-8') as output:
    output.write(world)
