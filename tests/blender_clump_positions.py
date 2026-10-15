"""Check position transfer and guards with generated skin data."""

import base64
import copy
import hashlib
import importlib
import struct
import sys
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace as Item
from unittest.mock import patch

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
from blender_ped_parts import ADDON_MODULE
positions = importlib.import_module(ADDON_MODULE + ".clump_positions")
normals = importlib.import_module(ADDON_MODULE + ".clump_normals")
modifier_state = positions.modifiers
shading_state = positions.normal_state
glb = importlib.import_module(ADDON_MODULE + ".glb_file")
clump = importlib.import_module(ADDON_MODULE + ".clump_source")


class Scene(dict):
    pass


class PositionTests(unittest.TestCase):
    def test_material_primitives_share_one_source_vertex_mapping(self):
        from io_scene_gltf2.io.imp.gltf2_io_binary import BinaryData
        mesh = Item(primitives=[Item(attributes={"POSITION": 7}, indices=0),
                                Item(attributes={"POSITION": 7}, indices=1)])
        gltf = Item(data=Item(meshes=[mesh]))
        mappings = {7: {"accessor": 3, "vertices": [8, 7, 6, 5]}}
        with patch.object(BinaryData, "decode_accessor", side_effect=[np.array([2, 0]), np.array([3, 2, 1])]):
            self.assertEqual(positions.imported_vertices(gltf, mappings, 4),
                             {"source_accessor": 3, "vertices": [8, 7, 6, 5]})

    def test_different_material_position_streams_do_not_guess_identities(self):
        mesh = Item(primitives=[Item(attributes={"POSITION": 7}, indices=None),
                                Item(attributes={"POSITION": 8}, indices=None)])
        gltf = Item(data=Item(meshes=[mesh]))
        mappings = {7: {"accessor": 3, "vertices": [0, 1, 2]}}
        self.assertEqual(positions.imported_vertices(gltf, mappings, 3), {"vertices": []})

    def test_two_matching_meshes_do_not_guess_an_owner(self):
        mesh = Item(primitives=[Item(attributes={"POSITION": 7}, indices=None)])
        gltf = Item(data=Item(meshes=[mesh, mesh]))
        mappings = {7: {"accessor": 3, "vertices": [0, 1, 2]}}
        self.assertEqual(positions.imported_vertices(gltf, mappings, 3), {"vertices": []})

    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.path = Path(self.temp.name) / "generated.glb"
        self.document = {
            "asset": {"version": "2.0"}, "buffers": [{"byteLength": 56}],
            "bufferViews": [{"buffer": 0, "byteLength": 56, "byteStride": 28}],
            "accessors": [
                {"bufferView": 0, "componentType": 5126, "count": 2, "type": "VEC3"},
                {"bufferView": 0, "byteOffset": 12, "componentType": 5126,
                 "count": 2, "type": "VEC4"}],
            "nodes": [{"mesh": 0, "skin": 0, "translation": [-0.0, 0, 0]}],
            "meshes": [{"primitives": [{"attributes": {"POSITION": 0, "WEIGHTS_0": 1}}]}]}
        self.binary = struct.pack("<14f", 1, 2, 3, 1, 0, 0, 0,
                                  4, 5, 6, 1, 0, 0, 0)
        glb.write(self.path, self.document, self.binary)
        raw = self.path.read_bytes().replace(b"-0.0", b"-0  ")
        self.path.write_bytes(raw)
        self.obj = Item(data=Item(vertices=[Item(co=np.array([1., 2., 3.])),
                                            Item(co=np.array([4., 5., 6.]))], shape_keys=None,
                                 update=lambda: None),
                        constraints=[], modifiers=[Item(type="ARMATURE")])
        self.scene = Scene()
        self.scene.objects = {"own": self.obj}
        self.saved = {"source": base64.b64encode(raw).decode(),
                      "source_hash": hashlib.sha256(raw).hexdigest(),
                      "position_signature": positions.signature(self.path),
                      "signature": clump.signature(self.path),
                      "positions": {"owner": "own", "accessor": 0,
                                    "positions": [[1, 2, 3], [4, 5, 6]],
                                    "inverse": [np.diag([2, 3, 4]).tolist()] * 2,
                                    "normals": {"custom": None, "smooth": [], "sharp": {}},
                                    "modifiers": "own rig"}}
        self.shading = self.enterContext(patch.object(positions, "normal_state",
                                                     return_value=self.saved["positions"]["normals"]))
        self.rig = self.enterContext(patch.object(positions, "modifiers",
                                                 return_value="own rig"))

    def test_position_changes_keep_signature(self):
        binary = bytearray(self.binary)
        struct.pack_into("<f", binary, 0, 8)
        document = copy.deepcopy(self.document)
        document["accessors"][0]["min"] = [8, 2, 3]
        glb.write(self.path, document, binary)
        self.assertEqual(positions.signature(self.path), self.saved["position_signature"])

    def test_note_accepts_original_vertex_mapping(self):
        self.obj.name = "own"
        record = copy.deepcopy(self.saved["positions"])
        record["skin"] = 0
        with patch.object(positions.ped_parts, "parts", return_value=[self.obj]):
            retained = positions.note(self.scene, self.document, [record])
        self.assertEqual(retained["owner"], "own")
        self.assertEqual(retained["accessor"], 0)

    def test_rigid_record_converts_axes_and_keeps_identity(self):
        document = copy.deepcopy(self.document)
        del document["nodes"][0]["skin"]
        glb.write(self.path, document, self.binary)
        self.obj.modifiers = []
        with patch.object(positions.ped_parts, "parts", return_value=[self.obj]):
            records = positions.rigid_record(self.scene, self.path,
                                             {0: {"accessor": 7, "vertices": [0, 1]}})
        self.assertEqual(records[0]["positions"], [[1, -3, 2], [4, -6, 5]])
        self.assertEqual(records[0]["source_accessor"], 7)
        self.assertIsNone(records[0]["skin"])
        np.testing.assert_array_equal(records[0]["inverse"], [np.eye(3)] * 2)

    def test_rigid_record_rejects_skin_and_modifiers(self):
        with patch.object(positions.ped_parts, "parts", return_value=[self.obj]):
            self.assertEqual(positions.rigid_record(self.scene, self.path, {}), [])
            document = copy.deepcopy(self.document)
            del document["nodes"][0]["skin"]
            glb.write(self.path, document, self.binary)
            self.assertEqual(positions.rigid_record(self.scene, self.path,
                             {0: {"accessor": 0, "vertices": [0, 1]}}), [])

    def test_rigid_materials_keep_copies_in_primitive_order(self):
        document = copy.deepcopy(self.document)
        del document["nodes"][0]["skin"]
        document["meshes"][0]["primitives"] *= 2
        document["nodes"].append({"mesh": 1, "extras": {"gtasa": {"collision": {}}}})
        glb.write(self.path, document, self.binary)
        self.obj.modifiers = []
        with patch.object(positions.ped_parts, "parts", return_value=[self.obj]):
            records = positions.rigid_record(self.scene, self.path,
                                             {0: {"accessor": 7, "vertices": [0, 1]}})
        self.assertEqual(records[0]["vertices"], [0, 1, 0, 1])
        self.assertEqual(records[0]["positions"], [[1, -3, 2], [4, -6, 5]] * 2)

    def test_rigid_materials_reject_different_source_streams(self):
        document = copy.deepcopy(self.document)
        del document["nodes"][0]["skin"]
        document["accessors"].append(copy.deepcopy(document["accessors"][0]))
        document["meshes"][0]["primitives"].append({"attributes": {"POSITION": 2}})
        glb.write(self.path, document, self.binary)
        self.obj.modifiers = []
        with patch.object(positions.ped_parts, "parts", return_value=[self.obj]):
            self.assertEqual(positions.rigid_record(self.scene, self.path,
                {0: {"accessor": 0, "vertices": [0, 1]},
                 2: {"accessor": 2, "vertices": [0, 1]}}), [])

    def test_unmodified_rigid_object_has_empty_modifier_state(self):
        self.obj.modifiers = []
        self.assertEqual(modifier_state(self.obj), [])

    def test_missing_normals_still_record_smoothing(self):
        self.obj.data.attributes = {}
        self.obj.data.polygons = [Item(use_smooth=True), Item(use_smooth=False)]
        self.assertEqual(shading_state(self.obj),
                         {"custom": None, "smooth": [True, False], "sharp": {}})

    def test_note_rejects_vertex_count_changed_by_import(self):
        document = copy.deepcopy(self.document)
        document["accessors"][0]["count"] = 3
        record = copy.deepcopy(self.saved["positions"])
        record["skin"] = 0
        with patch.object(positions.ped_parts, "parts", return_value=[self.obj]):
            self.assertIsNone(positions.note(self.scene, document, [record]))

    def test_note_accepts_known_imported_copies(self):
        self.obj.name = "own"
        record = copy.deepcopy(self.saved["positions"])
        record.update(skin=0, source_accessor=0, vertices=[0, 0])
        with patch.object(positions.ped_parts, "parts", return_value=[self.obj]):
            self.assertEqual(positions.note(self.scene, self.document, [record])["vertices"], [0, 0])

    def test_duplicate_edits_agree_and_write_source_once(self):
        record = self.saved["positions"]
        record["vertices"] = [0, 0]
        self.obj.data.vertices[0].co += [0.5, 1, 2]
        self.obj.data.vertices[1].co += [0.5, 1, 2]
        self.assertTrue(positions.restore(self.path, self.scene, self.saved))
        _, binary = glb.read(self.path)
        self.assertEqual(struct.unpack_from("<3f", binary), (2, 10, 0))
        self.assertEqual(binary[12:], self.binary[12:])

    def test_conflicting_duplicate_edits_keep_generic_output(self):
        self.saved["positions"]["vertices"] = [0, 0]
        self.obj.data.vertices[0].co += [0.5, 1, 2]
        raw = self.path.read_bytes()
        self.assertFalse(positions.restore(self.path, self.scene, self.saved))
        self.assertEqual(self.path.read_bytes(), raw)

    def test_face_preparation_maps_copies_to_original_indices(self):
        shared = importlib.import_module(ADDON_MODULE + ".shared_faces")
        document = copy.deepcopy(self.document)
        binary = self.binary + struct.pack("<6H", 0, 1, 0, 0, 1, 0)
        document["buffers"][0]["byteLength"] = len(binary)
        document["bufferViews"].append({"buffer": 0, "byteOffset": 56, "byteLength": 12})
        document["accessors"].append({"bufferView": 1, "componentType": 5123,
                                      "count": 6, "type": "SCALAR"})
        document["meshes"][0]["primitives"][0]["indices"] = 2
        glb.write(self.path, document, binary)
        target = Path(self.temp.name) / "prepared.glb"
        mappings = {}
        self.assertEqual(shared.prepare_import(str(self.path), str(target), mappings), 1)
        prepared, _ = glb.read(target)
        index = prepared["meshes"][0]["primitives"][0]["attributes"]["POSITION"]
        self.assertEqual(mappings[index], {"accessor": 0, "vertices": [0, 1, 0, 1, 0]})
        self.assertNotIn("_RS_SOURCE_VERTEX", prepared["meshes"][0]["primitives"][0]["attributes"])

    def test_interleaved_weight_change_disables_transfer(self):
        binary = bytearray(self.binary)
        struct.pack_into("<f", binary, 12, 0.5)
        glb.write(self.path, self.document, binary)
        self.assertFalse(positions.restore(self.path, self.scene, self.saved))

    def test_rig_and_topology_changes_disable_transfer(self):
        for change in (lambda doc: doc["nodes"][0].update(translation=[1, 0, 0]),
                       lambda doc: doc["meshes"][0]["primitives"][0].update(mode=1)):
            document = copy.deepcopy(self.document)
            change(document)
            glb.write(self.path, document, self.binary)
            self.assertFalse(positions.restore(self.path, self.scene, self.saved))

    def test_delta_uses_inverse_and_axis_conversion(self):
        self.obj.data.vertices[0].co += [0.5, 1, 2]
        self.assertTrue(positions.restore(self.path, self.scene, self.saved))
        document, binary = glb.read(self.path)
        self.assertEqual(struct.unpack_from("<3f", binary), (2, 10, 0))
        self.assertEqual(binary[12:], self.binary[12:])
        self.assertEqual(document["nodes"], self.document["nodes"])
        self.assertEqual(document["accessors"][0]["min"], [2, 5, 0])
        self.assertIn(b"-0.0", self.path.read_bytes())

    def test_changed_shading_disables_transfer(self):
        self.shading.return_value = {"custom": None, "smooth": [True], "sharp": {}}
        self.assertFalse(positions.restore(self.path, self.scene, self.saved))

    def test_changed_modifier_disables_transfer(self):
        self.rig.return_value = "edited rig"
        self.assertFalse(positions.restore(self.path, self.scene, self.saved))

    def test_corrupt_cache_preserves_destination(self):
        raw = self.path.read_bytes()
        self.saved["source_hash"] = "corrupt"
        with self.assertRaisesRegex(ValueError, "corrupt"):
            positions.restore(self.path, self.scene, self.saved)
        self.assertEqual(self.path.read_bytes(), raw)

    def test_nonfinite_edit_preserves_destination(self):
        raw = self.path.read_bytes()
        self.obj.data.vertices[0].co[0] = float("nan")
        with self.assertRaisesRegex(ValueError, "non-finite"):
            positions.restore(self.path, self.scene, self.saved)
        self.assertEqual(self.path.read_bytes(), raw)

    def test_capture_preserves_inputs_and_restores_hook(self):
        from io_scene_gltf2.blender.imp import mesh
        original = mesh.skin_into_bind_pose

        def transform(gltf, skin_idx, joints, weights, locs, normals):
            for array in locs:
                array[:] = array @ np.diag([2, 3, 4]) + [5, 6, 7]

        locs = [np.array([[1., 2., 3.]], dtype=np.float32)]
        with patch.object(mesh, "skin_into_bind_pose", transform), \
                patch(ADDON_MODULE + ".skin_affine.capture", return_value=None):
            with positions.captured() as records:
                mesh.skin_into_bind_pose(None, 0, None, None, locs, None)
            self.assertIs(mesh.skin_into_bind_pose, transform)
        self.assertIs(mesh.skin_into_bind_pose, original)
        self.assertEqual(len(locs), 1)
        np.testing.assert_allclose(locs[0], [[7, 12, 19]])
        np.testing.assert_allclose(records[0]["inverse"], [np.diag([0.5, 1/3, 0.25])])

    def test_failed_capture_restores_hook_and_probe_list(self):
        from io_scene_gltf2.blender.imp import mesh
        original = mesh.skin_into_bind_pose
        locs = [np.zeros((1, 3), dtype=np.float32)]
        with patch.object(mesh, "skin_into_bind_pose", side_effect=RuntimeError("own error")), \
                patch(ADDON_MODULE + ".skin_affine.capture", return_value=None):
            with self.assertRaisesRegex(RuntimeError, "own error"):
                with positions.captured():
                    mesh.skin_into_bind_pose(None, 0, None, None, locs, None)
        self.assertIs(mesh.skin_into_bind_pose, original)
        self.assertEqual(len(locs), 1)

    def test_singular_skin_does_not_record_transfer(self):
        from io_scene_gltf2.blender.imp import mesh

        def collapse(gltf, skin_idx, joints, weights, locs, normals):
            for array in locs:
                array[:] = 0

        locs = [np.ones((1, 3), dtype=np.float32)]
        with patch.object(mesh, "skin_into_bind_pose", collapse), \
                patch(ADDON_MODULE + ".skin_affine.capture", return_value=None):
            with positions.captured() as records:
                mesh.skin_into_bind_pose(None, 0, None, None, locs, None)
        self.assertEqual(records, [])
        self.assertEqual(len(locs), 1)
        np.testing.assert_array_equal(locs[0], np.zeros((1, 3)))

    def baseline_case(self):
        self.scene[clump.SOURCE] = "own cache"
        self.obj.data.vertices[0].co += [0.5, 1, 2]
        document = copy.deepcopy(self.document)
        document["meshes"][0]["primitives"][0]["mode"] = 1
        glb.write(self.path, document, self.binary)
        return document

    def test_changed_export_merging_uses_checked_baseline(self):
        self.baseline_case()

        def export(path):
            self.assertNotIn(clump.SOURCE, self.scene)
            self.assertEqual(list(self.obj.data.vertices[0].co), [1, 2, 3])
            glb.write(path, self.document, self.binary)
            return {"FINISHED"}, ()

        self.assertTrue(positions.restore(self.path, self.scene, self.saved, export))
        self.assertEqual(list(self.obj.data.vertices[0].co), [1.5, 3, 5])
        self.assertEqual(self.scene[clump.SOURCE], "own cache")
        _, binary = glb.read(self.path)
        self.assertEqual(struct.unpack_from("<3f", binary), (2, 10, 0))

    def test_baseline_rejects_other_exported_edits(self):
        document = self.baseline_case()

        def export(path):
            glb.write(path, document, self.binary)
            return {"FINISHED"}, ()

        self.assertFalse(positions.restore(self.path, self.scene, self.saved, export))
        self.assertEqual(list(self.obj.data.vertices[0].co), [1.5, 3, 5])
        self.assertEqual(self.scene[clump.SOURCE], "own cache")

    def test_required_baseline_rejects_masked_geometry_change(self):
        self.saved["positions"]["complete_baseline"] = True
        binary = bytearray(self.binary)
        struct.pack_into("<f", binary, 0, 9)

        def export(path):
            glb.write(path, self.document, binary)
            return {"FINISHED"}, ()

        self.assertEqual(positions.signature(self.path), self.saved["position_signature"])
        raw = self.path.read_bytes()
        self.assertFalse(positions.restore(self.path, self.scene, self.saved, export))
        self.assertEqual(self.path.read_bytes(), raw)

    def test_baseline_error_restores_vertices_and_reference(self):
        self.baseline_case()

        def export(path):
            raise RuntimeError("own export failure")

        raw = self.path.read_bytes()
        with self.assertRaisesRegex(RuntimeError, "own export failure"):
            positions.restore(self.path, self.scene, self.saved, export)
        self.assertEqual(self.path.read_bytes(), raw)
        self.assertEqual(list(self.obj.data.vertices[0].co), [1.5, 3, 5])
        self.assertEqual(self.scene[clump.SOURCE], "own cache")


class NormalTests(unittest.TestCase):
    def setUp(self):
        self.previous = {"custom": [[1, 2], [3, 4]], "smooth": [True], "sharp": {}}
        self.current = copy.deepcopy(self.previous)
        self.current["custom"][0] = [7, 8]
        self.record = {"normals": self.previous, "accessor": 0, "vertices": [0, 1],
                       "positions": [[0, 0, 0], [0, 0, 0]],
                       "inverse": [np.diag([2, 3, 4]).tolist()] * 2}
        self.obj = Item(data=Item(loops=[Item(vertex_index=0), Item(vertex_index=1)],
                                  corner_normals=[Item(vector=[1, 1, 0])] * 2))
        self.document = {"nodes": [{"mesh": 0}], "meshes": [{"primitives": [
            {"attributes": {"POSITION": 0, "NORMAL": 1}}]}],
            "accessors": [{"count": 2}, {"count": 2, "componentType": 5126,
                           "type": "VEC3", "bufferView": 0, "byteOffset": 4}],
            "bufferViews": [{"byteOffset": 4, "byteStride": 16}]}

    def test_normal_uses_inverse_skin_direction_and_axes(self):
        edits = normals.changes(self.obj, self.record, self.document, self.current)
        self.assertEqual(edits["accessor"], 1)
        self.assertEqual(set(edits["values"]), {0})
        np.testing.assert_allclose(edits["values"][0], [2/np.sqrt(13), 0, -3/np.sqrt(13)])

    def test_interleaved_write_keeps_other_stream_bytes(self):
        edits = normals.changes(self.obj, self.record, self.document, self.current)
        binary = bytearray(range(40))
        before = bytes(binary)
        normals.write(self.document, binary, edits)
        self.assertEqual(binary[:8], before[:8])
        self.assertEqual(binary[20:], before[20:])
        np.testing.assert_allclose(struct.unpack_from("<3f", binary, 8), edits["values"][0])

    def test_normal_bounds_update_without_adding_missing_bounds(self):
        self.document["accessors"][1]["min"] = [-9, -9, -9]
        binary = bytearray(40)
        struct.pack_into("<3f", binary, 24, 1, 2, 3)
        normals.write(self.document, binary, {"accessor": 1, "values": {0: [-1, 4, 0]}})
        self.assertEqual(self.document["accessors"][1]["min"], [-1, 2, 0])
        self.assertNotIn("max", self.document["accessors"][1])

    def test_conflicting_corner_edits_keep_generic_output(self):
        self.obj.data.loops[1].vertex_index = 0
        self.assertIsNone(normals.changes(self.obj, self.record, self.document, self.current))
        self.current["custom"][1] = [9, 10]
        self.obj.data.corner_normals[1] = Item(vector=[0, 0, 1])
        self.assertIsNone(normals.changes(self.obj, self.record, self.document, self.current))

    def test_agreeing_copies_write_one_source_normal(self):
        self.record["vertices"] = [0, 0]
        self.current["custom"][1] = [9, 10]
        edits = normals.changes(self.obj, self.record, self.document, self.current)
        self.assertEqual(set(edits["values"]), {0})

    def test_smoothing_or_missing_source_normals_disables_transfer(self):
        self.current["smooth"] = [False]
        self.assertIsNone(normals.changes(self.obj, self.record, self.document, self.current))
        self.current["smooth"] = [True]
        del self.document["meshes"][0]["primitives"][0]["attributes"]["NORMAL"]
        self.assertIsNone(normals.changes(self.obj, self.record, self.document, self.current))

    def test_nonfinite_normal_is_rejected(self):
        self.obj.data.corner_normals[0] = Item(vector=[float("nan"), 0, 0])
        with self.assertRaisesRegex(ValueError, "non-finite"):
            normals.changes(self.obj, self.record, self.document, self.current)


if __name__ == "__main__":
    unittest.main(argv=[sys.argv[0]])
