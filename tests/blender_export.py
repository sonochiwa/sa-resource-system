"""Export failure regression tests with generated geometry, no game files."""

import sys
import importlib
import hashlib
import unittest
import tempfile
from pathlib import Path
from unittest import mock
from types import SimpleNamespace

import bpy

sys.path.insert(0, str(Path(__file__).resolve().parent))
from blender_ped_parts import ADDON_MODULE, PedPartsTests, glb_file, ped_parts
image_merge = importlib.import_module(ADDON_MODULE + ".image_merge")
io_ops = importlib.import_module(ADDON_MODULE + ".io_ops")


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


class ImageMergeTests(unittest.TestCase):
    def fixture(self, png=b"PNG", dds=b"DDS"):
        binary = b"PNG" + b"DDS" + png + dds
        chunks = [b"PNG", b"DDS", png, dds]
        offset = 0
        views = []
        for chunk in chunks:
            views.append({"buffer": 0, "byteOffset": offset, "byteLength": len(chunk)})
            offset += len(chunk)
        document = {"images": [{"name": "tex", "bufferView": 0, "mimeType": "image/png"},
                               {"name": "tex.dds", "bufferView": 1, "mimeType": "image/vnd-ms.dds"},
                               {"name": "tex.001", "bufferView": 2, "mimeType": "image/png"},
                               {"name": "tex.dds", "bufferView": 3, "mimeType": "image/vnd-ms.dds"}],
                    "bufferViews": views,
                    "textures": [{"source": 0, "extensions": {glb_file.DDS_EXTENSION: {"source": 1}}},
                                 {"source": 2, "extensions": {glb_file.DDS_EXTENSION: {"source": 3}}}],
                    "materials": [{"pbrMetallicRoughness": {"baseColorTexture": {"index": 0}}}]}
        return document, binary

    def test_identical_png_and_dds_remap_both_links(self):
        document, binary = self.fixture()
        self.assertEqual(image_merge.deduplicate(document, binary), 2)
        self.assertEqual(len(document["images"]), 2)
        self.assertEqual(document["textures"][0], document["textures"][1])
        self.assertEqual(glb_file.dds_links(document), {0: 1})

    def test_different_png_bytes_remain_distinct(self):
        document, binary = self.fixture(png=b"different PNG")
        image_merge.deduplicate(document, binary)
        self.assertNotEqual(document["textures"][0]["source"], document["textures"][1]["source"])

    def test_different_dds_bytes_keep_png_sources_distinct(self):
        document, binary = self.fixture(dds=b"different DDS")
        self.assertEqual(image_merge.deduplicate(document, binary), 0)
        self.assertEqual(len(document["images"]), 4)

    def test_different_texture_names_remain_distinct(self):
        document, binary = self.fixture()
        document["images"][2]["name"] = "another texture"
        image_merge.deduplicate(document, binary)
        self.assertNotEqual(document["textures"][0]["source"], document["textures"][1]["source"])

    def test_missing_dds_alternative_keeps_png_sources_distinct(self):
        document, binary = self.fixture()
        document["textures"][1].pop("extensions")
        image_merge.deduplicate(document, binary)
        self.assertNotEqual(document["textures"][0]["source"], document["textures"][1]["source"])
        self.assertNotIn("extensions", document["textures"][1])

    def test_different_explicit_filters_keep_png_sources_distinct(self):
        document, binary = self.fixture()
        document["samplers"] = [{"magFilter": 9728}, {"magFilter": 9729}]
        for index, texture in enumerate(document["textures"]):
            texture["sampler"] = index
        document["materials"].append({"pbrMetallicRoughness": {"baseColorTexture": {"index": 1}}})
        image_merge.deduplicate(document, binary)
        self.assertNotEqual(document["textures"][0]["source"], document["textures"][1]["source"])

    def test_used_copy_wins_over_unused_earlier_copy(self):
        document, binary = self.fixture()
        document["materials"][0]["pbrMetallicRoughness"]["baseColorTexture"]["index"] = 1
        image_merge.deduplicate(document, binary)
        self.assertEqual(document["images"][document["textures"][1]["source"]]["bufferView"], 2)
        self.assertEqual(document["textures"][0], document["textures"][1])

    def test_shared_accessor_storage_remains_valid(self):
        document, binary = self.fixture()
        document["accessors"] = [{"bufferView": 2}]
        image_merge.deduplicate(document, binary)
        self.assertEqual(document["accessors"][0]["bufferView"], 2)
        self.assertEqual(glb_file.view_bytes(document, binary, 2), b"PNG")


class ValidationTests(unittest.TestCase):
    def setUp(self):
        self.folder = tempfile.TemporaryDirectory(prefix="rs_validate_")
        self.addCleanup(self.folder.cleanup)
        self.exe = Path(self.folder.name) / "not-a-converter.exe"
        self.exe.write_text("not executable")
        self.prefs = SimpleNamespace(converter_path=str(self.exe), game_directory="")
        patcher = mock.patch.object(io_ops, "preferences", return_value=self.prefs)
        patcher.start()
        self.addCleanup(patcher.stop)
        self.report = bpy.data.texts.get(io_ops.REPORT_TEXT) or bpy.data.texts.new(io_ops.REPORT_TEXT)
        self.report.from_string("previous successful validation")

    def test_unlaunchable_converter_replaces_old_report(self):
        code, output = io_ops.run_validate(bpy.context, "model.glb")
        self.assertEqual(code, 1)
        self.assertIn("cannot start ResourceConverter", output)
        self.assertEqual(self.report.as_string(), output)

    def test_missing_configured_converter_reports_error(self):
        self.exe.unlink()
        code, output = io_ops.run_validate(bpy.context, "model.glb")
        self.assertEqual(code, 1)
        self.assertIn("not found", output)
        self.assertEqual(self.report.as_string(), output)

    def test_unconfigured_validation_does_not_leave_old_success(self):
        self.prefs.converter_path = ""
        self.assertIsNone(io_ops.run_validate(bpy.context, "model.glb"))
        self.assertNotIn("previous successful", self.report.as_string())

    def test_start_error_is_reported_without_traceback(self):
        messages = []
        operator = SimpleNamespace(report=lambda level, message: messages.append((level, message)))
        io_ops.report_validate(operator, bpy.context, "model.glb")
        self.assertEqual(messages[0][0], {"ERROR"})
        self.assertIn("cannot start ResourceConverter", messages[0][1])

    def test_real_converter_refreshes_success_and_failure(self):
        PedPartsTests.setUp(self)
        self.prefs.converter_path = str(Path(__file__).resolve().parents[1] / "build" / "ResourceConverter.exe")
        self.assertEqual(PedPartsTests.export(self), {"FINISHED"})
        code, output = io_ops.run_validate(bpy.context, str(self.path))
        self.assertEqual(code, 0, output)
        self.assertIn("1 asset(s) checked: 0 error(s)", output)
        self.assertEqual(self.report.as_string(), output)
        self.path.write_bytes(b"broken GLB")
        code, output = io_ops.run_validate(bpy.context, str(self.path))
        self.assertEqual(code, 1, output)
        self.assertNotIn("0 error(s)", output)
        self.assertEqual(self.report.as_string(), output)


if __name__ == "__main__":
    suite = unittest.TestSuite(unittest.defaultTestLoader.loadTestsFromTestCase(test)
                               for test in (ExportTests, ImageMergeTests, ValidationTests))
    if not unittest.TextTestRunner(verbosity=2).run(suite).wasSuccessful():
        raise RuntimeError("Blender export tests failed")
