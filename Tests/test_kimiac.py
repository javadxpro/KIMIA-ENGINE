#!/usr/bin/env python3
"""Unit tests for the KIMIA Game Language MVP parser."""
from __future__ import annotations

import importlib.util
import tempfile
import unittest
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SPEC = importlib.util.spec_from_file_location("kimiac", ROOT / "Tools" / "kimiac.py")
assert SPEC and SPEC.loader
KIMIAC = importlib.util.module_from_spec(SPEC)
sys.modules[SPEC.name] = KIMIAC
SPEC.loader.exec_module(KIMIAC)


class KimiacTests(unittest.TestCase):
    def test_parses_street_iran_game_manifest(self) -> None:
        project = KIMIAC.parse_project(ROOT / "Games" / "street_iran.kgame")
        self.assertEqual(project.game_id, "street-iran")
        self.assertEqual(project.title, "فوتبال خیابونی ایران")
        self.assertEqual(project.world, "Worlds/street_iran.kimia")
        self.assertEqual(project.target, "web")

    def test_rejects_duplicate_fields_with_line_number(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            path = Path(temporary) / "bad.kgame"
            path.write_text(
                'KIMIA_GAME 1\ngame street-demo\ngame second-demo\n'
                'title "Demo"\nworld "Worlds/street_iran.kimia"\ntarget web\n',
                encoding="utf-8",
            )
            with self.assertRaisesRegex(ValueError, r"bad\.kgame:3: duplicate field 'game'"):
                KIMIAC.parse_project(path)

    def test_rejects_unknown_targets_and_worlds(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            path = Path(temporary) / "bad.kgame"
            prefix = 'KIMIA_GAME 1\ngame demo-game\ntitle "Demo"\n'
            path.write_text(prefix + 'world "Worlds/street_iran.kimia"\ntarget exe\n', encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "supports target 'web' only"):
                KIMIAC.parse_project(path)
            path.write_text(prefix + 'world "Worlds/other.kimia"\ntarget web\n', encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "currently supports world"):
                KIMIAC.parse_project(path)


if __name__ == "__main__":
    unittest.main()
