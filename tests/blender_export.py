"""Export failure regression tests with generated geometry, no game files."""

import sys
import hashlib
import unittest
from pathlib import Path
from unittest import mock

import bpy

sys.path.insert(0, str(Path(__file__).resolve().parent))
from blender_ped_parts import PedPartsTests
from resource_system import glb_file, io_ops, ped_parts


class ExportTests(unittest.TestCase):
    setUp = PedPartsTests.setUp
    export = PedPartsTests.export

    def assert_cancelled(self):
        try:
            result = self.export()
        except RuntimeError:
            result = {"CANCELLED"}
        self.assertEqual(result, {"CANCELLED"})
        self.assertEqual(self.path.read_bytes(), b"previous GLB")
        self.assertEqual(list(self.path.parent.glob(".gtasa_export_*")), [])
        self.assertFalse(any(c.name.startswith("GTA SA ped export") for c in bpy.data.collections))

    def test_postprocessing_failure_preserves_previous_file(self):
        self.path.write_bytes(b"previous GLB")
        with mock.patch.object(glb_file, "restore", side_effect=ValueError("broken image metadata")):
            self.assert_cancelled()

    def test_generic_export_failure_preserves_previous_file(self):
        self.path = self.path.parent.parent / "weapons" / "test.glb"
        self.path.parent.mkdir()
        self.path.write_bytes(b"previous GLB")
        with mock.patch.object(glb_file, "restore", side_effect=ValueError("broken image metadata")):
            self.assert_cancelled()

    def test_cancelled_export_preserves_previous_file(self):
        self.path.write_bytes(b"previous GLB")

        def cancel(context, path, options):
            Path(path).write_bytes(b"partial exporter output")
            return {"CANCELLED"}

        with mock.patch.object(ped_parts, "export_scene", side_effect=cancel):
            self.assert_cancelled()

    def test_exporter_exception_preserves_previous_file(self):
        self.path.write_bytes(b"previous GLB")

        def fail(context, path, options):
            Path(path).write_bytes(b"partial exporter output")
            raise RuntimeError("exporter failed")

        with mock.patch.object(ped_parts, "export_scene", side_effect=fail):
            self.assert_cancelled()

    def test_replace_failure_preserves_previous_file(self):
        self.path.write_bytes(b"previous GLB")
        with mock.patch.object(io_ops.os, "replace", side_effect=PermissionError("destination locked")):
            self.assert_cancelled()

    def test_success_replaces_previous_file(self):
        self.path.write_bytes(b"previous GLB")
        self.assertEqual(self.export(), {"FINISHED"})
        document, _ = glb_file.read(str(self.path))
        self.assertEqual(len(document["meshes"]), 2)
        self.assertEqual(list(self.path.parent.glob(".gtasa_export_*")), [])

    def test_failure_does_not_create_new_destination(self):
        with mock.patch.object(glb_file, "restore", side_effect=ValueError("broken image metadata")):
            try:
                result = self.export()
            except RuntimeError:
                result = {"CANCELLED"}
        self.assertEqual(result, {"CANCELLED"})
        self.assertFalse(self.path.exists())
        self.assertEqual(list(self.path.parent.iterdir()), [])

    def _export_shared_texture(self, duplicate=False, suffix=False, nearest=False):
        texture = self.path.parent.parent / "textures" / "shared.png"
        texture.parent.mkdir()
        if suffix:
            other = bpy.data.images.new("shared", width=2, height=2)
            self.addCleanup(lambda: bpy.data.images.remove(other))
        image = bpy.data.images.new("shared", width=2, height=2)
        self.addCleanup(lambda: bpy.data.images.remove(image))
        image.filepath_raw = str(texture)
        image.file_format = "PNG"
        image.save()
        image[glb_file.URI] = "../textures/shared.png"
        image[glb_file.SHA256] = hashlib.sha256(texture.read_bytes()).hexdigest()
        image[glb_file.SAMPLER] = [9729, 9985, 10497, 10497]
        image[glb_file.DDS_URI] = "../textures/shared.dds"
        if duplicate:
            other = bpy.data.images.new("shared", width=2, height=2)
            self.addCleanup(lambda: bpy.data.images.remove(other))
        material = bpy.data.materials.new("shared texture")
        material.use_nodes = True
        node = material.node_tree.nodes.new("ShaderNodeTexImage")
        node.image = image
        if nearest:
            node.interpolation = "Closest"
        material.node_tree.links.new(node.outputs["Color"],
                                     material.node_tree.nodes.get("Principled BSDF").inputs["Base Color"])
        self.parts[0].data.materials.append(material)
        self.assertEqual(self.export(), {"FINISHED"})
        document, _ = glb_file.read(str(self.path))
        self.assertIn("../textures/shared.png", [entry.get("uri") for entry in document["images"]])
        self.assertIn("../textures/shared.dds", [entry.get("uri") for entry in document["images"]])
        self.assertIn(9984 if nearest else 9985,
                      [entry.get("minFilter") for entry in document["samplers"]])
        self.assertTrue((self.path.parent / "../textures/shared.png").is_file())
        self.assertEqual(list(self.path.parent.glob(".gtasa_export_*")), [])

    def test_relative_image_uri_survives_staging(self):
        self._export_shared_texture()

    def test_duplicate_image_name_preserves_origins(self):
        self._export_shared_texture(duplicate=True)

    def test_suffixed_image_preserves_its_own_origins(self):
        self._export_shared_texture(suffix=True)

    def test_changed_interpolation_keeps_exported_filter(self):
        self._export_shared_texture(nearest=True)


if __name__ == "__main__":
    suite = unittest.defaultTestLoader.loadTestsFromTestCase(ExportTests)
    if not unittest.TextTestRunner(verbosity=2).run(suite).wasSuccessful():
        raise RuntimeError("Blender export tests failed")
