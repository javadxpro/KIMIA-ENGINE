#!/usr/bin/env python3
"""Regression tests for the read-only OBJ material dependency checker."""
from __future__ import annotations

import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
TOOL = ROOT / "Tools" / "check_obj_materials.py"
FACE = "v 0 0 0\nv 1 0 0\nv 0 1 0\nusemtl paint\nf 1 2 3\n"


class ObjMaterialCheckTests(unittest.TestCase):
    def setUp(self) -> None:
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.model = self.root / "models" / "model.obj"
        self.model.parent.mkdir()

    def write(self, name: str, contents: str) -> Path:
        path = self.root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(contents, encoding="utf-8")
        return path

    def run_tool(self, *args: str, root: Path | None = None) -> subprocess.CompletedProcess[str]:
        return subprocess.run([sys.executable, str(TOOL), "--root", str(root or self.root), *args],
                              text=True, capture_output=True, check=False)

    def test_valid_material_texture_and_read_only(self) -> None:
        self.write("models/model.obj", "mtllib model.mtl\n" + FACE)
        self.write("models/model.mtl", "newmtl paint\nmap_Kd -s 1 1 1 ../textures/a.png\n")
        self.write("textures/a.png", "not decoded by this checker")
        before = {p.relative_to(self.root): p.read_bytes() for p in self.root.rglob("*") if p.is_file()}
        result = self.run_tool(str(self.root / "models"))
        after = {p.relative_to(self.root): p.read_bytes() for p in self.root.rglob("*") if p.is_file()}
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("geometry and texture decoding not checked", result.stdout)
        self.assertEqual(before, after)

    def test_missing_mtl_and_missing_library(self) -> None:
        self.write("models/model.obj", "mtllib absent.mtl\n" + FACE)
        result = self.run_tool(str(self.model))
        self.assertEqual(result.returncode, 1)
        self.assertIn("missing file: absent.mtl", result.stderr)
        self.write("models/model.obj", FACE)
        result = self.run_tool(str(self.model))
        self.assertEqual(result.returncode, 1)
        self.assertIn("no mtllib", result.stderr)

    def test_missing_material_and_missing_texture(self) -> None:
        self.write("models/model.obj", "mtllib model.mtl\n" + FACE)
        self.write("models/model.mtl", "newmtl other\nKd 1 1 1\n")
        result = self.run_tool(str(self.model))
        self.assertEqual(result.returncode, 1)
        self.assertIn("material 'paint' not found", result.stderr)
        self.write("models/model.mtl", "newmtl paint\nmap_Kd absent.png\n")
        result = self.run_tool(str(self.model))
        self.assertEqual(result.returncode, 1)
        self.assertIn("missing file: absent.png", result.stderr)

    def test_first_library_and_first_duplicate_material_are_used(self) -> None:
        self.write("models/model.obj", "mtllib first.mtl\nmtllib second.mtl\n" + FACE)
        self.write("models/first.mtl", "newmtl paint\nmap_Kd missing.png\nnewmtl paint\nmap_Kd ok.png\n")
        self.write("models/ok.png", "data")
        result = self.run_tool(str(self.model))
        self.assertEqual(result.returncode, 1)
        self.assertIn("extra mtllib ignored", result.stderr)
        self.assertIn("missing file: missing.png", result.stderr)

    def test_last_map_and_unused_material(self) -> None:
        self.write("models/model.obj", "mtllib model.mtl\n" + FACE)
        self.write("models/model.mtl", "newmtl unused\nmap_Kd absent.png\nnewmtl paint\n"
                   "map_Kd missing.png\nmap_Kd ok.jpg\n")
        self.write("models/ok.jpg", "data")
        result = self.run_tool(str(self.model))
        self.assertEqual(result.returncode, 0, result.stderr)

    def test_reference_escaping_root_absolute_and_symlink_are_rejected(self) -> None:
        self.write("models/model.obj", "mtllib ../../outside.mtl\n" + FACE)
        result = self.run_tool(str(self.model))
        self.assertEqual(result.returncode, 1)
        self.assertIn("escapes asset root", result.stderr)
        self.write("models/model.obj", "mtllib C:\\outside.mtl\n" + FACE)
        result = self.run_tool(str(self.model))
        self.assertIn("absolute reference", result.stderr)
        outside = Path(tempfile.mkdtemp())
        self.addCleanup(lambda: outside.rmdir())
        (self.root / "models" / "outside").symlink_to(outside, target_is_directory=True)
        self.write("models/model.obj", "mtllib outside/file.mtl\n" + FACE)
        result = self.run_tool(str(self.model))
        self.assertIn("escapes asset root", result.stderr)
        result = self.run_tool(str(self.root / "models"))
        self.assertIn("directory symlink not scanned", result.stderr)

    def test_symlinked_mtl_uses_the_link_directory_for_textures(self) -> None:
        self.write("models/model.obj", "mtllib model.mtl\n" + FACE)
        self.write("materials/real.mtl", "newmtl paint\nmap_Kd paint.png\n")
        (self.root / "models" / "model.mtl").symlink_to(self.root / "materials" / "real.mtl")
        self.write("models/paint.png", "data")
        result = self.run_tool(str(self.model))
        self.assertEqual(result.returncode, 0, result.stderr)
        (self.root / "models" / "paint.png").unlink()
        self.write("materials/paint.png", "data")
        result = self.run_tool(str(self.model))
        self.assertEqual(result.returncode, 1)
        self.assertIn("missing file: paint.png", result.stderr)

    def test_symlinked_obj_uses_the_link_directory_for_mtl(self) -> None:
        self.write("original/mesh.obj", "mtllib model.mtl\n" + FACE)
        self.model.symlink_to(self.root / "original" / "mesh.obj")
        self.write("models/model.mtl", "newmtl paint\n")
        result = self.run_tool(str(self.model))
        self.assertEqual(result.returncode, 0, result.stderr)
        result = self.run_tool(str(self.model.parent))
        self.assertEqual(result.returncode, 0, result.stderr)

    def test_ignored_statements_and_extension_policy(self) -> None:
        self.write("models/model.obj", "mtllib model.mtl\n# usemtl other\n" + FACE)
        self.write("models/model.mtl", "map_Kd ignored.png\nnewmtl paint\nmap_Kd foo.bmp\n")
        self.write("models/foo.bmp", "data")
        result = self.run_tool(str(self.model))
        self.assertEqual(result.returncode, 1)
        self.assertIn("outside PNG/JPEG asset policy", result.stderr)
        self.assertNotIn("ignored.png", result.stderr)

    def test_empty_and_input_outside_root_fail(self) -> None:
        self.assertIn("no OBJ files found", self.run_tool(str(self.root)).stderr)
        result = self.run_tool(str(ROOT / "assets"))
        self.assertEqual(result.returncode, 1)
        self.assertIn("outside asset root", result.stderr)

    def test_plain_model_does_not_require_material(self) -> None:
        self.write("models/model.obj", "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n")
        result = self.run_tool(str(self.model))
        self.assertEqual(result.returncode, 0, result.stderr)

    def test_rejects_multiple_names_that_engine_does_not_read(self) -> None:
        self.write("models/model.obj", "mtllib a.mtl b.mtl\n" + FACE.replace("usemtl paint", "usemtl paint extra"))
        self.write("models/a.mtl", "newmtl paint extra\n")
        result = self.run_tool(str(self.model))
        self.assertEqual(result.returncode, 1)
        self.assertIn("only the first mtllib filename", result.stderr)
        self.assertIn("only the first material-name word", result.stderr)

    def test_real_street_models(self) -> None:
        result = self.run_tool(str(ROOT / "assets" / "street"), root=ROOT)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("8 OBJ file(s)", result.stdout)


if __name__ == "__main__":
    unittest.main()
