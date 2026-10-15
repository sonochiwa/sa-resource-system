"""Check changed-weight affine reconstruction with generated skin data."""

import copy
import importlib
import struct
import sys
import unittest
from unittest.mock import patch
from pathlib import Path
from types import SimpleNamespace as Item

import numpy as np
from mathutils import Matrix

sys.path.insert(0, str(Path(__file__).resolve().parent))
from blender_ped_parts import ADDON_MODULE

affine = importlib.import_module(ADDON_MODULE + ".skin_affine")
rebuild = importlib.import_module(ADDON_MODULE + ".skin_rebuild")
streams = importlib.import_module(ADDON_MODULE + ".topology_streams")
shared = importlib.import_module(ADDON_MODULE + ".shared_faces")


class SkinRebuildTests(unittest.TestCase):
    def setUp(self):
        self.affine = {"names": ["own0", "own1"], "matrices": [
            [[2, 0, 0, 3], [0, 3, 0, 4], [0, 0, -4, 5], [0, 0, 0, 1]],
            np.eye(4).tolist()]}
        self.vertex = Item(co=[5, 10, -7], groups=[Item(group=0, weight=1)])

    def point(self, origin=None):
        return affine.point(self.vertex, self.affine, origin, [[[0, 1]]])

    def test_affine_capture_includes_translation_and_joint_names(self):
        gltf = Item(data=Item(skins=[Item(joints=[0, 1], inverse_bind_matrices=None)]),
                    vnodes={i: Item(bind_arma_mat=Matrix(matrix), blender_bone_name="own" + str(i))
                            for i, matrix in enumerate(self.affine["matrices"])})
        captured = affine.capture(gltf, 0)
        self.assertEqual({key: captured[key] for key in self.affine}, self.affine)
        self.assertEqual(captured["joints"], [0, 1])
        self.assertEqual(captured["binds"], self.affine["matrices"])

    def test_new_point_undoes_scale_translation_reflection_and_axes(self):
        state = self.point()
        raw = rebuild.row("POSITION", b"", state, {}, {}, [], {}, {})
        np.testing.assert_allclose(struct.unpack("<3f", raw), [1, 3, -2])

    def test_changed_weights_use_normalized_matrix_but_keep_raw_values(self):
        self.vertex.groups = [Item(group=0, weight=1), Item(group=1, weight=3)]
        state = self.point(0)
        self.assertFalse(state["same_weights"])
        matrix = .25 * np.array(self.affine["matrices"][0]) + .75 * np.eye(4)
        np.testing.assert_allclose(state["inverse"], np.linalg.inv(matrix[:3, :3]))
        self.assertEqual(state["joints"], [1, 0, 0, 0])
        self.assertEqual(state["weights"], [3, 1, 0, 0])

    def test_normal_uses_inverse_linear_without_translation(self):
        state = self.point()
        raw = rebuild.row("NORMAL", struct.pack("<3f", 1, 0, 0), state, {}, {}, [], {}, {})
        self.assertEqual(struct.unpack("<3f", raw), (1, 0, 0))

    def test_invalid_weights_and_singular_correction_are_rejected(self):
        for values in ([], [float("nan")], [-1], [1] * 5):
            self.vertex.groups = [Item(group=0, weight=value) for value in values]
            with self.assertRaises(ValueError):
                self.point()
        self.vertex.groups = [Item(group=0, weight=1)]
        self.affine["matrices"][0][0] = [0, 0, 0, 0]
        with self.assertRaisesRegex(ValueError, "singular"):
            self.point()

    def test_invalid_position_and_normal_leave_no_output(self):
        self.vertex.co = [float("inf"), 0, 0]
        with self.assertRaisesRegex(ValueError, "non-finite"):
            self.point()
        self.vertex.co = [0, 0, 0]
        with self.assertRaisesRegex(ValueError, "normal"):
            rebuild.row("NORMAL", struct.pack("<3f", 0, 0, 0), self.point(), {}, {}, [], {}, {})

    def test_unchanged_source_weights_and_position_bytes_are_retained(self):
        record = {"vertices": [0], "positions": [[5, 10, -7]],
                  "inverse": [np.eye(3).tolist()]}
        original = struct.pack("<3f", -0.0, 2, 3)
        state = self.point(0)
        self.assertTrue(state["same_weights"])
        self.assertEqual(rebuild.row("POSITION", b"", state, record, {}, [original], {}, {}), original)
        self.assertEqual(rebuild.row("WEIGHTS_0", b"", state, record, {}, [b"own"], {}, {}), b"own")

    def test_new_skin_rows_keep_source_joint_component_width(self):
        state = self.point()
        raw = rebuild.row("JOINTS_0", b"", state, {}, {}, [], {"componentType": 5121}, {})
        self.assertEqual(raw, b"\0\0\0\0")
        raw = rebuild.row("WEIGHTS_0", b"", state, {}, {}, [], {}, {})
        self.assertEqual(struct.unpack("<4f", raw), (1, 0, 0, 0))

    def test_rest_translation_retains_unchanged_source_normal_bytes(self):
        state = self.point(0)
        record = {"vertices": [0], "affine": {"previous": self.affine["matrices"]}}
        raw = struct.pack("<3f", -0.0, 0, 1)
        self.assertEqual(rebuild.retained_normal(state, record, [raw]), raw)

    def test_meaningful_rest_direction_change_reconstructs_normals(self):
        state = self.point(0)
        record = {"vertices": [0], "affine": {"previous": [np.eye(4).tolist()] * 2}}
        state["linear"] = np.array([[0, -1, 0], [1, 0, 0], [0, 0, 1]], dtype=np.float32)
        self.assertIsNone(rebuild.retained_normal(state, record, [struct.pack("<3f", 1, 0, 0)]))

    def test_new_or_reweighted_points_do_not_retain_old_rest_normals(self):
        record = {"vertices": [0], "affine": {"previous": self.affine["matrices"]}}
        for origin in (None, 0):
            state = self.point(origin)
            state["same_weights"] = False
            self.assertIsNone(rebuild.retained_normal(state, record, [struct.pack("<3f", 1, 0, 0)]))

    def test_rest_edit_preserves_source_weights_clipped_by_blender(self):
        self.affine["rest"] = True
        self.vertex.groups = [Item(group=0, weight=1), Item(group=1, weight=1)]
        record = {"vertices": [0], "affine": self.affine}
        previous = {"JOINTS_0": [bytes([0, 1, 0, 0])], "WEIGHTS_0": [struct.pack("<4f", 3, 1, 0, 0)]}
        source = rebuild.source_rows(previous, {"componentType": 5121})
        state = affine.point(self.vertex, self.affine, 0, [[[0, 1], [1, 1]]], source[0])
        expected = .75 * np.array(self.affine["matrices"][0]) + .25 * np.eye(4)
        np.testing.assert_allclose(state["inverse"], np.linalg.inv(expected[:3, :3]))
        self.assertEqual(state["weights"], [3, 1, 0, 0])
        self.assertEqual(rebuild.row("WEIGHTS_0", b"", state, record, {}, previous["WEIGHTS_0"], {}, {}),
                         previous["WEIGHTS_0"][0])

    def test_source_weights_precede_a_singular_clipped_weight_correction(self):
        self.affine["matrices"] = [np.eye(4).tolist(), np.diag([-1, -1, -1, 1]).tolist()]
        self.vertex.groups = [Item(group=0, weight=1), Item(group=1, weight=1)]
        previous = [[[0, 1], [1, 1]]]
        with self.assertRaisesRegex(ValueError, "singular"):
            affine.point(self.vertex, self.affine, 0, previous)
        source = ([0, 1, 0, 0], [3, 1, 0, 0])
        state = affine.point(self.vertex, self.affine, 0, previous, source)
        np.testing.assert_allclose(state["inverse"], 2 * np.eye(3))
        self.assertTrue(state["source_skin"])

    def test_unchanged_compact_colour_survives_rest_and_weight_edits(self):
        state = self.point(0)
        state.update({"rest": True, "same_weights": False})
        raw = struct.pack("<4f", 127 / 255, 0, 1, 1)
        previous = [bytes([127, 0, 255, 255])]
        saved = {"rows": {"COLOR_0": [[raw.hex()]]}}
        original, current = {"componentType": 5121}, {"componentType": 5126}
        self.assertEqual(rebuild.row("COLOR_0", raw, state, {"vertices": [0]}, saved,
                                     previous, original, current), previous[0])
        self.assertIsNone(rebuild.row("COLOR_0", struct.pack("<4f", .5, 0, 1, 1), state,
                                      {"vertices": [0]}, saved, previous, original, current))

    def test_incompatible_auxiliary_layout_uses_general_export(self):
        self.assertIsNone(rebuild.row("COLOR_0", b"own", self.point(), {}, {}, [],
                                      {"componentType": 5121}, {"componentType": 5126}))

    def fixture(self):
        source = {"buffers": [{"byteLength": 0}], "bufferViews": [], "accessors": [],
                  "skins": [{"joints": [0, 1]}], "meshes": [{"primitives": [{"attributes": {}}]}]}
        binary = bytearray()
        item = streams.primitive(source)
        for key, kind, code, component, values in (
                ("POSITION", "VEC3", "3f", 5126, [(0, 0, 0), (1, 0, 0), (0, 1, 0)]),
                ("NORMAL", "VEC3", "3f", 5126, [(0, 0, 1)] * 3),
                ("JOINTS_0", "VEC4", "4B", 5121, [(0, 0, 0, 0)] * 3),
                ("WEIGHTS_0", "VEC4", "4f", 5126, [(1, 0, 0, 0)] * 3)):
            item["attributes"][key] = shared._add_accessor(source, binary,
                {"componentType": component, "type": kind}, [struct.pack("<" + code, *v) for v in values])
        item["indices"] = shared._add_indices(source, binary, [[0, 1, 2]], 3)
        document, current = copy.deepcopy(source), bytearray(binary)
        streams.primitive(document)["attributes"][streams.TAG] = shared._add_accessor(document, current,
            {"componentType": 5126, "type": "SCALAR"}, [struct.pack("<f", i) for i in range(3)])
        return source, binary, document, current

    def test_full_stream_rebuild_keeps_orientation_and_joint_mapping(self):
        source, binary, document, current = self.fixture()
        obj = Item(data=Item(vertices=[Item(co=[i, 0, 0], groups=[Item(group=1, weight=1)])
                                      for i in range(3)], attributes={}))
        record = {"affine": {"names": ["own0", "own1"], "matrices": [np.eye(4).tolist()] * 2},
                  "identity": "own", "positions": [[0, 0, 0]], "vertices": [0]}
        obj.data.attributes["own"] = Item(domain="POINT", data_type="INT", data=[Item(value=0)] * 3)
        saved = {"rows": {key: [] for key in streams.primitive(source)["attributes"]},
                 "weights": {"vertices": [[[0, 1]]]}, "reverse": True}
        rows, triangles = rebuild.merge(source, binary, document, current, obj, record, saved)
        self.assertEqual(triangles, [[2, 1, 0]])
        self.assertEqual(rows["JOINTS_0"], [b"\1\0\0\0"] * 3)
        self.assertEqual([struct.unpack("<3f", row) for row in rows["POSITION"]],
                         [(0, 0, 0), (1, 0, 0), (2, 0, 0)])

    def test_rest_normal_retention_does_not_overwrite_changed_geometry(self):
        source, binary, document, current = self.fixture()
        item = streams.primitive(document)
        item["attributes"]["NORMAL"] = shared._add_accessor(document, current,
            {"componentType": 5126, "type": "VEC3"}, [struct.pack("<3f", 1, 0, 0)] * 3)
        obj = Item(data=Item(vertices=[Item(co=[i, 0, 0], groups=[Item(group=0, weight=1)])
                                      for i in range(3)], loops=[Item(vertex_index=i) for i in range(3)],
                            polygons=[Item(loop_start=0, loop_total=3)], attributes={}))
        obj.data.attributes["own"] = Item(domain="POINT", data_type="INT", data=[Item(value=i) for i in range(3)])
        matrices = [np.eye(4).tolist()] * 2
        record = {"affine": {"names": ["own0", "own1"], "matrices": matrices,
                             "previous": matrices, "rest": True}, "identity": "own",
                  "positions": [[i, 0, 0] for i in range(3)], "vertices": [0, 1, 2], "normals": {}}
        saved = {"rows": {key: [] for key in streams.primitive(source)["attributes"]},
                 "weights": {"vertices": [[[0, 1]]] * 3}, "reverse": False,
                 "geometry": rebuild.geometry(obj)}
        with patch.object(rebuild.clump_positions, "normal_state", return_value={}):
            rows, _ = rebuild.merge(source, binary, document, current, obj, record, saved)
            self.assertEqual(rows["NORMAL"], [struct.pack("<3f", 0, 0, 1)] * 3)
            obj.data.vertices[0].co[0] += .1
            rows, _ = rebuild.merge(source, binary, document, current, obj, record, saved)
            self.assertEqual([struct.unpack("<3f", row) for row in rows["NORMAL"]], [(1, 0, 0)] * 3)

    def test_used_joint_list_preserves_order_and_adds_new_influences(self):
        source, _, _, _ = self.fixture()
        streams.primitive(source)["extras"] = {"gtasa": {"usedJoints": [1]}}
        obj = Item(data=Item(vertices=[Item(groups=[Item(group=0, weight=1)])]))
        rebuild.used_joints(source, obj)
        self.assertEqual(streams.primitive(source)["extras"]["gtasa"]["usedJoints"], [1, 0])

    def test_missing_identities_use_each_points_current_weights(self):
        obj = Item(data=Item(vertices=[self.vertex], attributes={}))
        record = {"affine": self.affine, "positions": [[0, 0, 0]], "identity": "missing"}
        state = affine.points(obj, record, [[[1, 1]]])[0]
        self.assertIsNone(state["origin"])
        self.assertFalse(state["same_weights"])
        np.testing.assert_allclose(state["inverse"], np.diag([.5, 1/3, -.25]))

    def test_group_reordering_refuses_source_joint_mapping(self):
        obj = Item(data=Item(shape_keys=None), constraints=[],
                   vertex_groups=[Item(name="own1"), Item(name="own0")])
        scene = Item(objects={"own": obj})
        record = {"owner": "own", "affine": self.affine, "modifiers": []}
        with patch.object(affine.clump_positions, "modifiers", return_value=[]):
            self.assertIsNone(affine.owner(scene, record))


if __name__ == "__main__":
    unittest.main(argv=[sys.argv[0]])
