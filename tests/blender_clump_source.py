"""Guard complete-scene source retention without game assets."""

import importlib
import hashlib
import json
import struct
import sys
import tempfile
import unittest
from unittest.mock import patch
from pathlib import Path

import bpy

sys.path.insert(0, str(Path(__file__).resolve().parent))
from blender_ped_parts import ADDON_MODULE
clump = importlib.import_module(ADDON_MODULE + ".clump_source")
glb = importlib.import_module(ADDON_MODULE + ".glb_file")


class ClumpSourceTests(unittest.TestCase):
    def test_large_source_record_uses_bounded_lines_without_mutating_input(self):
        import base64
        raw = bytes(range(256)) * 8192
        saved = {"source": base64.b64encode(raw).decode(), "positions": [[0, 1, 2]] * 100}
        text = clump.source_text(saved)
        self.assertLessEqual(max(map(len, text.splitlines())), 4110)
        self.assertIsInstance(saved["source"], str)
        self.assertEqual(clump.source_bytes(json.loads(text)), raw)

    def test_old_source_string_remains_readable(self):
        self.assertEqual(clump.source_bytes({"source": "b3du"}), b"own")

    def test_corrupt_source_chunks_are_rejected(self):
        import binascii
        with self.assertRaises(binascii.Error):
            clump.source_bytes({"source": ["b3du", "!"]})

    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.path = Path(self.temp.name) / "own.glb"
        self.scene = bpy.data.scenes.new("own clump retention")
        self.addCleanup(lambda: bpy.data.scenes.remove(self.scene))

    def document(self, extra=None):
        return {"asset": {"version": "2.0"}, "nodes": [{"name": "own", "translation": [0, 0, 0]}],
                "scenes": [{"nodes": [0], **({"extras": extra} if extra else {})}]}

    def record(self):
        text = bpy.data.texts.new("own source fixture")
        self.addCleanup(lambda: bpy.data.texts.remove(text))
        import base64
        text.from_string(json.dumps({"signature": clump.signature(self.path),
                                     "source_hash": hashlib.sha256(b"own original bytes").hexdigest(),
                                     "source": base64.b64encode(b"own original bytes").decode()}))
        self.scene[clump.SOURCE] = text.name

    def test_private_source_reference_does_not_change_signature(self):
        glb.write(str(self.path), self.document(), b"")
        expected = clump.signature(self.path)
        glb.write(str(self.path), self.document({clump.SOURCE: "own reference"}), b"")
        self.assertEqual(clump.signature(self.path), expected)

    def test_unchanged_export_restores_source(self):
        glb.write(str(self.path), self.document(), b"")
        self.record()
        self.assertTrue(clump.restore(self.path, self.scene))
        self.assertEqual(self.path.read_bytes(), b"own original bytes")

    def test_edited_export_is_not_overwritten(self):
        glb.write(str(self.path), self.document(), b"")
        self.record()
        document = self.document({clump.SOURCE: "own reference"})
        document["nodes"][0]["translation"][0] = 1
        glb.write(str(self.path), document, b"")
        self.assertFalse(clump.restore(self.path, self.scene))
        exported, _ = glb.read(str(self.path))
        self.assertEqual(exported["nodes"][0]["translation"][0], 1)
        self.assertNotIn(clump.SOURCE, exported["scenes"][0]["extras"])

    def test_nonempty_scene_disables_source_note(self):
        self.assertFalse(clump.note("unused.glb", self.scene, None, False))
        self.assertEqual(self.scene[clump.SOURCE], "")

    def test_binary_edit_changes_signature(self):
        glb.write(str(self.path), self.document(), b"own1")
        expected = clump.signature(self.path)
        glb.write(str(self.path), self.document(), b"own2")
        self.assertNotEqual(clump.signature(self.path), expected)

    def test_corrupt_source_does_not_replace_destination(self):
        glb.write(str(self.path), self.document(), b"")
        original = self.path.read_bytes()
        self.record()
        text = bpy.data.texts[self.scene[clump.SOURCE]]
        saved = json.loads(text.as_string())
        saved["source_hash"] = "corrupted"
        text.from_string(json.dumps(saved))
        with self.assertRaisesRegex(ValueError, "corrupt"):
            clump.restore(self.path, self.scene)
        self.assertEqual(self.path.read_bytes(), original)

    def import_generated_model(self, draw_distance=None, with_normals=False, root_data=None):
        original_scene = bpy.context.window.scene
        self.addCleanup(lambda: setattr(bpy.context.window, "scene", original_scene))
        bpy.context.window.scene = self.scene
        document = {
            "asset": {"version": "2.0"}, "buffers": [{"byteLength": 44}],
            "bufferViews": [{"buffer": 0, "byteLength": 36},
                            {"buffer": 0, "byteOffset": 36, "byteLength": 6}],
            "accessors": [
                {"bufferView": 0, "componentType": 5126, "count": 3, "type": "VEC3",
                 "min": [0, 0, 0], "max": [1, 1, 0]},
                {"bufferView": 1, "componentType": 5123, "count": 3, "type": "SCALAR"}],
            "meshes": [{"primitives": [{"attributes": {"POSITION": 0}, "indices": 1}]}],
            "nodes": [{"name": "own generated root", "mesh": 0,
                       "extras": {"gtasa": {"role": "root"}}}],
            "scenes": [{"nodes": [0]}], "scene": 0}
        if draw_distance is not None:
            document["nodes"][0]["extras"]["gtasa"]["drawDistance"] = draw_distance
        if root_data:
            document["nodes"][0]["extras"]["gtasa"].update(root_data)
        binary = struct.pack("<9f3H", 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 1, 2)
        if with_normals:
            binary += b"\0\0" + struct.pack("<9f", *([0, 0, 1] * 3))
            document["buffers"][0]["byteLength"] = len(binary)
            document["bufferViews"].append({"buffer": 0, "byteOffset": 44, "byteLength": 36})
            document["accessors"].append({"bufferView": 2, "componentType": 5126,
                                          "count": 3, "type": "VEC3"})
            document["meshes"][0]["primitives"][0]["attributes"]["NORMAL"] = 2
        glb.write(self.path, document, binary)
        raw = self.path.read_bytes()
        objects = set(bpy.data.objects)
        meshes = set(bpy.data.meshes)
        texts = set(bpy.data.texts)

        def cleanup():
            for obj in set(bpy.data.objects) - objects:
                bpy.data.objects.remove(obj, do_unlink=True)
            for mesh in set(bpy.data.meshes) - meshes:
                bpy.data.meshes.remove(mesh)
            for text in set(bpy.data.texts) - texts:
                bpy.data.texts.remove(text)

        self.addCleanup(cleanup)
        self.assertEqual(bpy.ops.import_scene.gtasa_glb(filepath=str(self.path)), {"FINISHED"})
        self.assertTrue(self.scene.get(clump.SOURCE))
        return raw

    def test_plain_model_import_restores_complete_source(self):
        raw = self.import_generated_model()
        dest = Path(self.temp.name) / "export.glb"
        self.assertEqual(bpy.ops.export_scene.gtasa_glb(filepath=str(dest), validate=False), {"FINISHED"})
        self.assertEqual(dest.read_bytes(), raw)

    def test_plain_model_position_edit_disables_complete_restore(self):
        raw = self.import_generated_model()
        obj = next(obj for obj in self.scene.objects if obj.type == "MESH")
        obj.data.vertices[0].co.x = 0.5
        dest = Path(self.temp.name) / "edited.glb"
        self.assertEqual(bpy.ops.export_scene.gtasa_glb(filepath=str(dest), validate=False), {"FINISHED"})
        self.assertNotEqual(dest.read_bytes(), raw)
        document, binary = glb.read(dest)
        accessor = document["accessors"][document["meshes"][0]["primitives"][0]["attributes"]["POSITION"]]
        view = document["bufferViews"][accessor["bufferView"]]
        start = view.get("byteOffset", 0) + accessor.get("byteOffset", 0)
        values = [struct.unpack_from("<3f", binary, start + i * view.get("byteStride", 12))
                  for i in range(accessor["count"])]
        self.assertIn((0.5, 0, 0), values)

    def test_draw_distance_edit_retains_original_geometry(self):
        raw = self.import_generated_model(10)
        data = importlib.import_module(ADDON_MODULE + ".gtasa_data")
        obj = next(obj for obj in self.scene.objects if obj.type == "MESH")
        data.put(obj, ("drawDistance",), 11)
        dest = Path(self.temp.name) / "distance.glb"
        self.assertEqual(bpy.ops.export_scene.gtasa_glb(filepath=str(dest), validate=False), {"FINISHED"})
        document, binary = glb.read(dest)
        source, original = glb.read(self.path)
        source["nodes"][0]["extras"]["gtasa"]["drawDistance"] = 11
        self.assertEqual(document, source)
        self.assertEqual(binary, original)
        self.assertNotEqual(dest.read_bytes(), raw)
        self.assertEqual(data.get(obj, ("drawDistance",)), 11)

    def wheel_model_fixture(self):
        self.import_generated_model(root_data={"vehicleType": "automobile", "wheels": {
            "model": None, "scaleFront": .7, "scaleRear": .8, "upgradeClass": 1}})
        data = importlib.import_module(ADDON_MODULE + ".gtasa_data")
        root = next(obj for obj in self.scene.objects if obj.type == "MESH")
        return data, root

    def test_wheel_reference_and_absent_preserve_original_streams_after_save(self):
        data, root = self.wheel_model_fixture()
        baseline, binary = glb.read(self.path)
        dest = Path(self.temp.name) / "wheel_reference.glb"
        for model in ("vehicles/upgrades/own_wheel", None, "ABSENT"):
            with self.subTest(model=model):
                if model == "ABSENT":
                    data.remove(root, ("wheels", "model"))
                else:
                    data.put(root, ("wheels", "model"), model)
                saved = str(Path(self.temp.name) / "wheel.blend")
                bpy.ops.wm.save_as_mainfile(filepath=saved)
                expected = json.loads(json.dumps(baseline))
                wheels = expected["nodes"][0]["extras"]["gtasa"]["wheels"]
                if model == "ABSENT":
                    del wheels["model"]
                else:
                    wheels["model"] = model
                self.assertEqual(bpy.ops.export_scene.gtasa_glb(
                    filepath=str(dest), validate=False), {"FINISHED"})
                actual, actual_binary = glb.read(dest)
                self.assertEqual(actual, expected)
                self.assertEqual(actual_binary, binary)

    def test_wheel_reference_with_vertex_edit_keeps_both_edits(self):
        data, root = self.wheel_model_fixture()
        data.put(root, ("wheels", "model"), "vehicles/upgrades/own_wheel")
        root.data.vertices[0].co.x = .5
        dest = Path(self.temp.name) / "wheel_position.glb"
        self.assertEqual(bpy.ops.export_scene.gtasa_glb(
            filepath=str(dest), validate=False), {"FINISHED"})
        baseline, binary = glb.read(self.path)
        actual, actual_binary = glb.read(dest)
        baseline["nodes"][0]["extras"]["gtasa"]["wheels"]["model"] = "vehicles/upgrades/own_wheel"
        for doc in (baseline, actual):
            doc["accessors"][0].pop("min", None)
            doc["accessors"][0].pop("max", None)
        self.assertEqual(actual, baseline)
        self.assertEqual(actual_binary[12:], binary[12:])
        self.assertEqual(struct.unpack_from("<3f", actual_binary), (.5, 0, 0))
        self.assertEqual(root.data.vertices[0].co.x, .5)
        self.assertEqual(data.get(root, ("wheels", "model")), "vehicles/upgrades/own_wheel")

    def test_wheel_sibling_edit_is_not_replaced_by_metadata_retention(self):
        data, root = self.wheel_model_fixture()
        data.put(root, ("wheels", "model"), "vehicles/upgrades/own_wheel")
        data.put(root, ("wheels", "scaleFront"), .9)
        dest = Path(self.temp.name) / "wheel_siblings.glb"
        self.assertEqual(bpy.ops.export_scene.gtasa_glb(
            filepath=str(dest), validate=False), {"FINISHED"})
        actual, _ = glb.read(dest)
        wheels = actual["nodes"][0]["extras"]["gtasa"]["wheels"]
        self.assertEqual(wheels["model"], "vehicles/upgrades/own_wheel")
        self.assertEqual(wheels["scaleFront"], .9)

    def test_wheel_baseline_failure_restores_root_and_destination(self):
        data, root = self.wheel_model_fixture()
        reference = self.scene[clump.SOURCE]
        saved = json.loads(bpy.data.texts[reference].as_string())
        data.remove(root, ("wheels", "model"))
        expected = data.read(root)
        raw = self.path.read_bytes()
        metadata = importlib.import_module(ADDON_MODULE + ".model_metadata")
        with self.assertRaisesRegex(RuntimeError, "own wheel failure"):
            metadata.restore(self.path, self.scene, saved,
                             lambda path: (_ for _ in ()).throw(RuntimeError("own wheel failure")))
        self.assertEqual(data.read(root), expected)
        self.assertEqual(self.scene[clump.SOURCE], reference)
        self.assertEqual(self.path.read_bytes(), raw)

    def test_old_distance_record_without_paths_remains_supported(self):
        self.import_generated_model(10)
        data = importlib.import_module(ADDON_MODULE + ".gtasa_data")
        root = next(obj for obj in self.scene.objects if obj.type == "MESH")
        text = bpy.data.texts[self.scene[clump.SOURCE]]
        saved = json.loads(text.as_string())
        saved["metadata"].pop("paths", None)
        text.from_string(clump.source_text(saved))
        data.put(root, ("drawDistance",), 11)
        dest = Path(self.temp.name) / "old_distance.glb"
        self.assertEqual(bpy.ops.export_scene.gtasa_glb(
            filepath=str(dest), validate=False), {"FINISHED"})
        expected, binary = glb.read(self.path)
        expected["nodes"][0]["extras"]["gtasa"]["drawDistance"] = 11
        self.assertEqual(glb.read(dest), (expected, binary))

    def test_initially_absent_wheel_model_can_become_explicit_null(self):
        self.import_generated_model(root_data={"vehicleType": "automobile",
                                              "wheels": {"scaleFront": .7}})
        data = importlib.import_module(ADDON_MODULE + ".gtasa_data")
        root = next(obj for obj in self.scene.objects if obj.type == "MESH")
        data.put(root, ("wheels", "model"), None)
        dest = Path(self.temp.name) / "new_null.glb"
        self.assertEqual(bpy.ops.export_scene.gtasa_glb(
            filepath=str(dest), validate=False), {"FINISHED"})
        expected, binary = glb.read(self.path)
        expected["nodes"][0]["extras"]["gtasa"]["wheels"]["model"] = None
        self.assertEqual(glb.read(dest), (expected, binary))

    def test_combined_position_and_distance_retain_source_streams(self):
        self.import_generated_model(10)
        data = importlib.import_module(ADDON_MODULE + ".gtasa_data")
        obj = next(obj for obj in self.scene.objects if obj.type == "MESH")
        data.put(obj, ("drawDistance",), 11)
        obj.data.vertices[0].co.x = 0.5
        dest = Path(self.temp.name) / "retained-both.glb"
        self.assertEqual(bpy.ops.export_scene.gtasa_glb(filepath=str(dest), validate=False), {"FINISHED"})
        source, original = glb.read(self.path)
        document, binary = glb.read(dest)
        source["nodes"][0]["extras"]["gtasa"]["drawDistance"] = 11
        for item in (source, document):
            item["accessors"][0].pop("min", None)
            item["accessors"][0].pop("max", None)
        self.assertEqual(document, source)
        self.assertEqual(binary[12:], original[12:])
        self.assertEqual(struct.unpack_from("<3f", binary), (0.5, 0, 0))
        self.assertEqual(obj.data.vertices[0].co.x, 0.5)
        self.assertEqual(data.get(obj, ("drawDistance",)), 11)

    def test_combined_edits_keep_other_root_fields(self):
        self.import_generated_model(10)
        data = importlib.import_module(ADDON_MODULE + ".gtasa_data")
        obj = next(obj for obj in self.scene.objects if obj.type == "MESH")
        data.put(obj, ("drawDistance",), 11)
        data.put(obj, ("flags",), ["drawLast"])
        obj.data.vertices[0].co.x = 0.5
        dest = Path(self.temp.name) / "other-fields.glb"
        self.assertEqual(bpy.ops.export_scene.gtasa_glb(filepath=str(dest), validate=False), {"FINISHED"})
        document, _ = glb.read(dest)
        root = document["nodes"][0]["extras"]["gtasa"]
        self.assertEqual(root["drawDistance"], 11)
        self.assertEqual(root["flags"], ["drawLast"])
        self.assertEqual(data.get(obj, ("flags",)), ["drawLast"])

    def test_geometry_plus_draw_distance_keeps_both_edits(self):
        self.import_generated_model(10)
        data = importlib.import_module(ADDON_MODULE + ".gtasa_data")
        obj = next(obj for obj in self.scene.objects if obj.type == "MESH")
        data.put(obj, ("drawDistance",), 11)
        obj.data.vertices[0].co.x = 0.5
        dest = Path(self.temp.name) / "both.glb"
        self.assertEqual(bpy.ops.export_scene.gtasa_glb(filepath=str(dest), validate=False), {"FINISHED"})
        document, binary = glb.read(dest)
        self.assertEqual(document["nodes"][0]["extras"]["gtasa"]["drawDistance"], 11)
        index = document["meshes"][0]["primitives"][0]["attributes"]["POSITION"]
        accessor = document["accessors"][index]
        view = document["bufferViews"][accessor["bufferView"]]
        start = view.get("byteOffset", 0) + accessor.get("byteOffset", 0)
        rows = [struct.unpack_from("<3f", binary, start + i * view.get("byteStride", 12))
                for i in range(accessor["count"])]
        self.assertIn((0.5, 0, 0), rows)
        self.assertEqual(obj.data.vertices[0].co.x, 0.5)
        self.assertEqual(data.get(obj, ("drawDistance",)), 11)

    def test_metadata_baseline_error_restores_scene(self):
        self.import_generated_model(10)
        data = importlib.import_module(ADDON_MODULE + ".gtasa_data")
        metadata = importlib.import_module(ADDON_MODULE + ".model_metadata")
        obj = next(obj for obj in self.scene.objects if obj.type == "MESH")
        reference = self.scene[clump.SOURCE]
        saved = json.loads(bpy.data.texts[reference].as_string())
        data.put(obj, ("drawDistance",), 11)

        def export(path):
            raise RuntimeError("own failure")

        with self.assertRaisesRegex(RuntimeError, "own failure"):
            metadata.restore(self.path, self.scene, saved, export)
        self.assertEqual(data.get(obj, ("drawDistance",)), 11)
        self.assertEqual(self.scene[clump.SOURCE], reference)

    def test_normal_edits_retain_all_other_streams(self):
        self.import_generated_model(with_normals=True)
        obj = next(obj for obj in self.scene.objects if obj.type == "MESH")
        obj.data.normals_split_custom_set_from_vertices([(0.2, 0.4, 0.8)] * 3)
        obj.data.update()
        expected = tuple(obj.data.corner_normals[0].vector)
        dest = Path(self.temp.name) / "normal.glb"
        self.assertEqual(bpy.ops.export_scene.gtasa_glb(filepath=str(dest), validate=False), {"FINISHED"})
        source, original = glb.read(self.path)
        document, binary = glb.read(dest)
        self.assertEqual(document, source)
        self.assertEqual(binary[:44], original[:44])
        self.assertNotEqual(binary[44:], original[44:])
        for actual, value in zip(struct.unpack_from("<3f", binary, 44),
                                 (expected[0], expected[2], -expected[1])):
            self.assertAlmostEqual(actual, value, places=6)

    def test_normal_baseline_error_restores_custom_data(self):
        raw = self.import_generated_model(with_normals=True)
        positions = importlib.import_module(ADDON_MODULE + ".clump_positions")
        obj = next(obj for obj in self.scene.objects if obj.type == "MESH")
        reference = self.scene[clump.SOURCE]
        saved = json.loads(bpy.data.texts[reference].as_string())
        obj.data.normals_split_custom_set_from_vertices([(0.2, 0.4, 0.8)] * 3)
        obj.data.vertices[0].co.x = 0.5
        obj.data.update()
        expected = positions.normal_state(obj)

        def export(path):
            raise RuntimeError("own normal failure")

        with self.assertRaisesRegex(RuntimeError, "normal failure"):
            positions.restore(self.path, self.scene, saved, export)
        self.assertEqual(positions.normal_state(obj), expected)
        self.assertEqual(obj.data.vertices[0].co.x, 0.5)
        self.assertEqual(self.scene[clump.SOURCE], reference)
        self.assertEqual(self.path.read_bytes(), raw)

    def test_combined_baseline_error_restores_both_edits(self):
        raw = self.import_generated_model(10)
        data = importlib.import_module(ADDON_MODULE + ".gtasa_data")
        metadata = importlib.import_module(ADDON_MODULE + ".model_metadata")
        obj = next(obj for obj in self.scene.objects if obj.type == "MESH")
        reference = self.scene[clump.SOURCE]
        saved = json.loads(bpy.data.texts[reference].as_string())
        data.put(obj, ("drawDistance",), 11)
        obj.data.vertices[0].co.x = 0.5
        document, binary = glb.read(self.path)
        binary = bytearray(binary)
        struct.pack_into("<f", binary, 0, 0.5)
        calls = []

        def export(path):
            calls.append(path)
            if len(calls) == 2:
                raise RuntimeError("own combined failure")
            glb.write(path, document, binary)
            return {"FINISHED"}, ()

        with self.assertRaisesRegex(RuntimeError, "combined failure"):
            metadata.restore(self.path, self.scene, saved, export)
        self.assertEqual(data.get(obj, ("drawDistance",)), 11)
        self.assertEqual(obj.data.vertices[0].co.x, 0.5)
        self.assertEqual(self.scene[clump.SOURCE], reference)
        self.assertEqual(self.path.read_bytes(), raw)

    def test_distance_composes_with_guarded_topology_result(self):
        self.import_generated_model(10)
        data = importlib.import_module(ADDON_MODULE + ".gtasa_data")
        metadata = importlib.import_module(ADDON_MODULE + ".model_metadata")
        obj = next(obj for obj in self.scene.objects if obj.type == "MESH")
        reference = self.scene[clump.SOURCE]
        saved = json.loads(bpy.data.texts[reference].as_string())
        data.put(obj, ("drawDistance",), 11)
        document, binary = glb.read(self.path)
        changed = bytearray(binary)
        struct.pack_into("<H", changed, 36, 1)

        def export(path):
            glb.write(path, document, changed)
            return {"FINISHED"}, ()

        def topology(path, scene, record, callback):
            self.assertEqual(data.get(obj, ("drawDistance",)), 10)
            self.assertNotIn(clump.SOURCE, scene)
            glb.write(path, document, changed)
            return True

        with patch.object(metadata.clump_positions, "restore", return_value=False):
            with patch.object(metadata.clump_topology, "restore", side_effect=topology):
                self.assertTrue(metadata.restore(self.path, self.scene, saved, export))
        result, result_binary = glb.read(self.path)
        self.assertEqual(result["nodes"][0]["extras"]["gtasa"]["drawDistance"], 11)
        self.assertEqual(result_binary, changed)
        self.assertEqual(data.get(obj, ("drawDistance",)), 11)
        self.assertEqual(self.scene[clump.SOURCE], reference)

    def test_topology_composition_error_restores_metadata(self):
        raw = self.import_generated_model(10)
        data = importlib.import_module(ADDON_MODULE + ".gtasa_data")
        metadata = importlib.import_module(ADDON_MODULE + ".model_metadata")
        obj = next(obj for obj in self.scene.objects if obj.type == "MESH")
        reference = self.scene[clump.SOURCE]
        saved = json.loads(bpy.data.texts[reference].as_string())
        data.put(obj, ("drawDistance",), 11)
        document, binary = glb.read(self.path)
        document["nodes"][0]["name"] = "own changed baseline"

        def export(path):
            glb.write(path, document, binary)
            return {"FINISHED"}, ()

        with patch.object(metadata.clump_positions, "restore", return_value=False):
            with patch.object(metadata.clump_topology, "restore", side_effect=RuntimeError("own topology failure")):
                with self.assertRaisesRegex(RuntimeError, "topology failure"):
                    metadata.restore(self.path, self.scene, saved, export)
        self.assertEqual(self.path.read_bytes(), raw)
        self.assertEqual(data.get(obj, ("drawDistance",)), 11)
        self.assertEqual(self.scene[clump.SOURCE], reference)


if __name__ == "__main__":
    unittest.main(argv=[sys.argv[0]])
