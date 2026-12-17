#!/usr/bin/env python3
"""Create a fresh disposable, deterministic drop-test arena, refusing overwrite.

Usage: python3 Tests/make_battleground_drop_http_world.py /tmp/drop-test.kimia
"""
import sys

if len(sys.argv) != 2:
    raise SystemExit(__doc__)
world = '''# KIMIA scene v1
# world name Disposable Drop Test
# profile name drop_test
# profile title Disposable Drop Test
# profile field 40 40
# profile player speed 4.5 jump 1
# profile team 2
# profile match 180
# profile ai 0
# profile camera chase
# profile arena on
# profile elimination on
# profile loot on
# profile armor on
# profile loot-drops on
# profile weapon 100 30 6 100 45 1.8
# env grass
e "Ground" mesh plane pos 0 0 0 scale 40 1 40 color 0.3 0.4 0.3
e "Player" mesh cube pos -6.4666666667 0.5 -4 scale 1 1 1 color 0.3 0.5 0.85
'''
with open(sys.argv[1], 'x', encoding='utf-8') as output:
    output.write(world)
