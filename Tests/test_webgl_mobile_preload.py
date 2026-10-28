#!/usr/bin/env python3
"""Check the static WebGL mobile preload mapping against the Kooche world."""
import re
import struct
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


class WebGLMobilePreloadTests(unittest.TestCase):
    def test_all_ifs_texture_references_map_to_mobile_variants(self):
        world = (ROOT / "Worlds/kooche_abuzar.kimia").read_text(encoding="utf-8")
        cmake = (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")
        target = cmake.split("add_executable(kimia_webgl Examples/WebGLApp.cpp)", 1)[1].split(
            "add_executable(kimia_webgl_light_demo", 1
        )[0]
        references = set(re.findall(r'assets/ifs/[^"\s]+\.png', world))
        mappings = re.findall(
            r'--preload-file \$\{CMAKE_CURRENT_SOURCE_DIR\}/(assets/ifs/mobile/[^@\s]+)@/(assets/ifs/[^"\s]+)',
            target,
        )
        self.assertTrue(references)
        self.assertEqual(len(mappings), len(references))
        self.assertEqual({destination for _, destination in mappings}, references)
        self.assertNotIn("assets/ifs@/assets/ifs", target)
        for source, destination in mappings:
            self.assertEqual(Path(source).name, Path(destination).name)
            data = (ROOT / source).read_bytes()[:24]
            self.assertEqual(data[:8], b"\x89PNG\r\n\x1a\n")
            width, height = struct.unpack(">II", data[16:24])
            self.assertTrue(0 < width <= 1024 and 0 < height <= 1024)
            self.assertIn("${CMAKE_CURRENT_SOURCE_DIR}/" + source, target)


if __name__ == "__main__":
    unittest.main()
