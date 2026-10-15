"""Check topology identity, stream merging and source rig guards."""

import copy
import importlib
import struct
import sys
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace as Item

import bpy
import bmesh
import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
from blender_ped_parts import ADDON_MODULE

streams = importlib.import_module(ADDON_MODULE + ".topology_streams")
topology = importlib.import_module(ADDON_MODULE + ".clump_topology")
shared = importlib.import_module(ADDON_MODULE + ".shared_faces")
identity = importlib.import_module(ADDON_MODULE + ".vertex_identity")
positions = importlib.import_module(ADDON_MODULE + ".clump_positions")


class TopologyTests(unittest.TestCase):
    def setUp(self):
        self.source = {"asset": {"version": "2.0"}, "buffers": [{"byteLength": 0}],
                       "bufferViews": [], "accessors": [], "nodes": [
                           {"name": "own root", "children": [1]}, {"mesh": 0, "skin": 0}],
                       "skins": [{"joints": [0]}],
                       "meshes": [{"primitives": [{"attributes": {}, "material": 0}]}]}
        self.binary = bytearray()
        item = streams.primitive(self.source)
        for key, kind, values in (
                ("POSITION", "VEC3", [[0, 0, 0], [1, 0, 0], [1, 1, 0], [0, 1, 0]]),
                ("NORMAL", "VEC3", [[0, 0, 1]] * 4),
                ("TEXCOORD_0", "VEC2", [[0, 0], [1, 0], [1, 1], [0, 1]]),
                ("JOINTS_0", "VEC4", [[0, 0, 0, 0]] * 4),
                ("WEIGHTS_0", "VEC4", [[1, 0, 0, 0]] * 4)):
            rows = [struct.pack("<" + "f" * len(row), *row) for row in values]
            item["attributes"][key] = shared._add_accessor(
                self.source, self.binary, {"componentType": 5126, "type": kind}, rows)
        item["indices"] = shared._add_indices(self.source, self.binary, [[0, 1, 2], [0, 2, 3]], 4)
        self.document = copy.deepcopy(self.source)
        self.current = bytearray(self.binary)
        self.record = {"vertices": [0, 1, 2, 3], "positions": [[0, 0, 0]] * 4,
                       "inverse": [np.eye(3).tolist()] * 4}
        self.replace(streams.TAG, [struct.pack("<f", i) for i in range(4)], "SCALAR")
        item = streams.primitive(self.document)
        self.saved = {"reverse": False, "rows": streams.captured(
            self.document, self.current, item, [0, 1, 2, 3], 4)}

    def replace(self, key, rows, kind=None):
        item = streams.primitive(self.document)
        template = (self.document["accessors"][item["attributes"][key]] if kind is None
                    else {"componentType": 5126, "type": kind})
        item["attributes"][key] = shared._add_accessor(self.document, self.current, template, rows)

    def indices(self, triangles):
        streams.primitive(self.document)["indices"] = shared._add_indices(
            self.document, self.current, triangles, 5)

    def merged(self):
        return streams.merge(self.source, self.binary, self.document, self.current,
                             self.record, self.saved)

    def test_deleted_face_keeps_all_source_vertex_rows(self):
        self.indices([[0, 2, 3]])
        rows, triangles = self.merged()
        self.assertEqual(triangles, [[0, 2, 3]])
        self.assertEqual(rows, streams.rows(self.source, self.binary, streams.primitive(self.source)))
        original = bytes(self.binary)
        nodes, skins = copy.deepcopy(self.source["nodes"]), copy.deepcopy(self.source["skins"])
        streams.write(self.source, self.binary, (rows, triangles))
        self.assertEqual(self.binary[:len(original)], original)
        self.assertEqual(self.source["nodes"], nodes)
        self.assertEqual(self.source["skins"], skins)

    def test_corner_normal_conflict_splits_only_its_source_vertex(self):
        values = streams.rows(self.document, self.current, streams.primitive(self.document))
        for key, rows in values.items():
            last = (struct.pack("<f", 0) if key == streams.TAG else
                    struct.pack("<3f", 1, 0, 0) if key == "NORMAL" else rows[0])
            self.replace(key, rows + [last])
        self.indices([[0, 1, 2], [4, 2, 3]])
        rows, triangles = self.merged()
        self.assertEqual(triangles, [[0, 1, 2], [4, 2, 3]])
        self.assertEqual(len(rows["POSITION"]), 5)
        self.assertEqual(rows["POSITION"][4], rows["POSITION"][0])
        self.assertEqual(rows["WEIGHTS_0"][4], rows["WEIGHTS_0"][0])
        self.assertEqual(struct.unpack("<3f", rows["NORMAL"][4]), (1, 0, 0))

    def test_identity_rejects_invalid_float_values(self):
        for value in (float("nan"), -1, 4, 0.5):
            self.assertIsNone(streams.identities([struct.pack("<f", value)], 4))

    def test_moved_point_uses_its_original_inverse_skin(self):
        self.record["inverse"][1] = np.diag([2, 3, 4]).tolist()
        self.indices([[0, 2, 1]])
        edited = [[0, 0, 0], [1, 2, 3], [0, 0, 0], [0, 0, 0]]
        rows, triangles = streams.merge(self.source, self.binary, self.document, self.current,
                                         self.record, self.saved, edited)
        self.assertEqual(struct.unpack("<3f", rows["POSITION"][1]), (3, 12, -6))
        self.assertEqual(triangles, [[0, 2, 1]])
        original = streams.rows(self.source, self.binary, streams.primitive(self.source))
        for key in original:
            if key != "POSITION":
                self.assertEqual(rows[key], original[key])

    def test_moved_copies_split_source_point(self):
        self.record["vertices"][3] = 0
        edited = [[0, 0, 0], [0, 0, 0], [0, 0, 0], [0, 1, 0]]
        rows, triangles = streams.merge(self.source, self.binary, self.document, self.current,
                                         self.record, self.saved, edited)
        self.assertEqual(len(rows["POSITION"]), 5)
        self.assertEqual(triangles, [[0, 1, 2], [0, 2, 4]])
        self.assertEqual(struct.unpack("<3f", rows["POSITION"][4]), (0, 0, -1))
        self.assertEqual(rows["WEIGHTS_0"][4], rows["WEIGHTS_0"][0])

    def test_nonfinite_moved_point_is_rejected(self):
        with self.assertRaisesRegex(ValueError, "non-finite"):
            streams.merge(self.source, self.binary, self.document, self.current,
                          self.record, self.saved, [[float("nan"), 0, 0]] * 4)

    def test_deleted_point_compacts_streams_and_remaps_moved_survivors(self):
        values = streams.rows(self.document, self.current, streams.primitive(self.document))
        for key, rows in values.items():
            self.replace(key, [rows[index] for index in (0, 2, 3)])
        self.indices([[0, 1, 2]])
        edited = {0: [0, 0, 0], 2: [0.25, 0, 0], 3: [0, 0, 0]}
        rows, triangles = streams.merge(self.source, self.binary, self.document, self.current,
                                         self.record, self.saved, edited, [3, 0, 2])
        self.assertEqual(triangles, [[0, 1, 2]])
        self.assertEqual([struct.unpack("<3f", row) for row in rows["POSITION"]],
                         [(0, 0, 0), (1.25, 1, 0), (0, 1, 0)])
        original = streams.rows(self.source, self.binary, streams.primitive(self.source))
        for key in original:
            if key != "POSITION":
                self.assertEqual(rows[key], [original[key][index] for index in (0, 2, 3)])

    def test_deleted_copy_keeps_source_point_used_by_another_copy(self):
        self.record["vertices"] = [0, 1, 2, 1]
        attributes = {"POSITION": [b"own0", b"own1", b"own2", b"unused"]}
        rows, triangles = streams.prune(attributes, [[0, 1, 2]], self.record, [0, 2, 3])
        self.assertEqual(rows, attributes)
        self.assertEqual(triangles, [[0, 1, 2]])

    def test_exported_identity_of_deleted_point_disables_merge(self):
        self.assertIsNone(streams.merge(self.source, self.binary, self.document, self.current,
                                         self.record, self.saved, None, [0, 2, 3]))

    def test_empty_export_disables_stream_reconstruction(self):
        item = streams.primitive(self.document)
        for index in item["attributes"].values():
            self.document["accessors"][index]["count"] = 0
        self.indices([])
        self.assertIsNone(streams.merge(self.source, self.binary, self.document, self.current,
                                         self.record, self.saved, {}, []))

    def test_incompatible_stream_layout_disables_merging(self):
        index = streams.primitive(self.source)["attributes"]["NORMAL"]
        self.source["accessors"][index]["componentType"] = 5122
        self.assertIsNone(self.merged())
        self.source["accessors"][index]["componentType"] = 5126
        self.source["accessors"][index]["count"] = 3
        self.assertIsNone(self.merged())

    def test_original_winding_is_detected(self):
        item = streams.primitive(self.document)
        self.indices([[2, 1, 0], [3, 2, 0]])
        self.assertTrue(streams.orientation(self.document, self.current, item, [0, 1, 2, 3],
                                           self.record, self.source, self.binary,
                                           streams.primitive(self.source)))
        self.indices([[0, 1, 3]])
        self.assertIsNone(streams.orientation(self.document, self.current, item, [0, 1, 2, 3],
                                             self.record, self.source, self.binary,
                                             streams.primitive(self.source)))

    def test_rig_structure_ignores_geometry_and_checks_bones(self):
        baseline = topology.structure(self.document, self.current)
        self.indices([[0, 2, 3]])
        self.assertEqual(topology.structure(self.document, self.current), baseline)
        self.document["nodes"][0]["translation"] = [1, 0, 0]
        self.assertNotEqual(topology.structure(self.document, self.current), baseline)

    def test_structure_checks_inverse_bind_bytes(self):
        index = shared._add_accessor(self.document, self.current,
                                     {"componentType": 5126, "type": "MAT4"},
                                     [struct.pack("<16f", *np.eye(4).reshape(-1))])
        self.document["skins"][0]["inverseBindMatrices"] = index
        baseline = topology.structure(self.document, self.current)
        view = self.document["bufferViews"][self.document["accessors"][index]["bufferView"]]
        struct.pack_into("<f", self.current, view["byteOffset"], 2)
        self.assertNotEqual(topology.structure(self.document, self.current), baseline)

    def test_edited_uv_bounds_are_updated(self):
        index = streams.primitive(self.source)["attributes"]["TEXCOORD_0"]
        self.source["accessors"][index].update(min=[0, 0], max=[1, 1])
        rows = streams.rows(self.document, self.current, streams.primitive(self.document))["TEXCOORD_0"]
        rows[0] = struct.pack("<2f", 2, 3)
        self.replace("TEXCOORD_0", rows)
        merged = self.merged()
        streams.write(self.source, self.binary, merged)
        index = streams.primitive(self.source)["attributes"]["TEXCOORD_0"]
        self.assertEqual(self.source["accessors"][index]["max"], [2, 3])

    def test_tagging_error_restores_original_mesh(self):
        mesh = bpy.data.meshes.new("own topology mesh")
        obj = bpy.data.objects.new("own topology owner", mesh)
        try:
            count = len(bpy.data.meshes)
            with self.assertRaisesRegex(RuntimeError, "own failure"):
                with topology.tagged(obj):
                    self.assertNotEqual(obj.data, mesh)
                    self.assertIn(streams.TAG, obj.data.attributes)
                    raise RuntimeError("own failure")
            self.assertEqual(obj.data, mesh)
            self.assertEqual(len(bpy.data.meshes), count)
        finally:
            bpy.data.objects.remove(obj)
            bpy.data.meshes.remove(mesh)

    def test_position_and_weight_changes_disable_topology_reuse(self):
        obj = Item(data=Item(vertices=[Item(co=[0, 0, 0], groups=[Item(group=0, weight=1)])],
                             shape_keys=None), constraints=[], modifiers=[],
                   vertex_groups=[Item(name="own bone")])
        scene = Item(objects={"own": obj})
        record = {"owner": "own", "positions": [[0, 0, 0]], "modifiers": []}
        saved = {"weights": topology.weights(obj)}
        self.assertIs(topology.unchanged_vertices(scene, record, saved), obj)
        obj.data.vertices[0].groups[0].weight = 0.5
        self.assertIsNone(topology.unchanged_vertices(scene, record, saved))
        obj.data.vertices[0].groups[0].weight = 1
        obj.data.vertices[0].co = [1, 0, 0]
        self.assertIsNone(topology.unchanged_vertices(scene, record, saved))

    def test_persistent_identity_follows_reordered_vertices_and_weights(self):
        mesh = bpy.data.meshes.new("own reordered mesh")
        mesh.from_pydata([(0, 0, 0), (1, 0, 0), (0, 1, 0)], [], [(0, 1, 2)])
        obj = bpy.data.objects.new("own reordered owner", mesh)
        group = obj.vertex_groups.new(name="own bone")
        for index in range(3):
            group.add([index], (index + 1) / 3, "REPLACE")
        record = {"owner": obj.name, "positions": [list(v.co) for v in mesh.vertices],
                  "modifiers": []}
        saved = {"weights": topology.weights(obj)}
        try:
            self.assertTrue(identity.capture(obj, record))
            self.assertTrue(identity.in_order(obj, record))
            bm = bmesh.new()
            try:
                bm.from_mesh(mesh)
                bm.verts.index_update()
                bm.verts.sort(key=lambda vertex: -vertex.index)
                bm.to_mesh(mesh)
            finally:
                bm.free()
            self.assertEqual(identity.read(obj, record), [2, 1, 0])
            mesh.vertices[0].co.x += 0.25
            scene = Item(objects={obj.name: obj})
            self.assertIs(topology.unchanged_vertices(scene, record, saved), obj)
            self.assertFalse(positions.restore("unused.glb", scene, {"positions": record}))
            with topology.tagged(obj, identity.read(obj, record)):
                self.assertEqual([item.value for item in obj.data.attributes[streams.TAG].data],
                                 [2, 1, 0])
            group.add([0], 0.5, "REPLACE")
            self.assertIsNone(topology.unchanged_vertices(scene, record, saved))
        finally:
            bpy.data.objects.remove(obj)
            bpy.data.meshes.remove(mesh)

    def test_missing_or_duplicated_identity_disables_both_paths(self):
        mesh = bpy.data.meshes.new("own identity mesh")
        mesh.from_pydata([(0, 0, 0), (1, 0, 0)], [], [])
        obj = bpy.data.objects.new("own identity owner", mesh)
        scene = Item(objects={obj.name: obj})
        record = {"owner": obj.name, "positions": [list(v.co) for v in mesh.vertices],
                  "modifiers": []}
        saved = {"weights": topology.weights(obj)}
        try:
            self.assertTrue(identity.capture(obj, record))
            self.assertFalse(identity.capture(obj, record))
            mesh.attributes[identity.NAME].data[1].value = 0
            self.assertIsNone(topology.unchanged_vertices(scene, record, saved))
            self.assertFalse(positions.restore("unused.glb", scene, {"positions": record}))
            mesh.attributes.remove(mesh.attributes[identity.NAME])
            self.assertIsNone(topology.unchanged_vertices(scene, record, saved))
            self.assertFalse(positions.restore("unused.glb", scene, {"positions": record}))
        finally:
            bpy.data.objects.remove(obj)
            bpy.data.meshes.remove(mesh)

    def test_deleted_and_reordered_points_check_only_surviving_weights(self):
        mesh = bpy.data.meshes.new("own deleted point mesh")
        mesh.from_pydata([(0, 0, 0), (1, 0, 0), (0, 1, 0), (1, 1, 0)], [],
                         [(0, 1, 2), (0, 2, 3)])
        obj = bpy.data.objects.new("own deleted point owner", mesh)
        group = obj.vertex_groups.new(name="own bone")
        for index in range(4):
            group.add([index], (index + 1) / 4, "REPLACE")
        record = {"owner": obj.name, "positions": [list(v.co) for v in mesh.vertices],
                  "modifiers": []}
        saved = {"weights": topology.weights(obj)}
        scene = Item(objects={obj.name: obj})
        try:
            self.assertTrue(identity.capture(obj, record))
            bm = bmesh.new()
            try:
                bm.from_mesh(mesh)
                bm.verts.ensure_lookup_table()
                bmesh.ops.delete(bm, geom=[bm.verts[1]], context="VERTS")
                bm.verts.index_update()
                bm.verts.sort(key=lambda vertex: -vertex.index)
                bm.to_mesh(mesh)
            finally:
                bm.free()
            self.assertEqual(identity.read(obj, record), [3, 2, 0])
            mesh.vertices[0].co.z += 0.125
            self.assertIs(topology.unchanged_vertices(scene, record, saved), obj)
            self.assertFalse(positions.restore("unused.glb", scene, {"positions": record}))
            group.add([0], 0.5, "REPLACE")
            self.assertIsNone(topology.unchanged_vertices(scene, record, saved))
        finally:
            bpy.data.objects.remove(obj)
            bpy.data.meshes.remove(mesh)

    def test_export_error_restores_scene_reference_and_mesh(self):
        mesh = bpy.data.meshes.new("own failing topology mesh")
        obj = bpy.data.objects.new("own failing topology owner", mesh)
        scene = bpy.data.scenes.new("own failing topology scene")
        scene.collection.objects.link(obj)
        scene["_rs_clump_source"] = "own reference"
        saved = {"positions": {"owner": obj.name, "positions": [], "modifiers": []},
                 "topology": {"weights": topology.weights(obj)}}
        try:
            with tempfile.TemporaryDirectory() as directory:
                path = Path(directory) / "own.glb"
                path.write_bytes(b"own destination")

                def export(target):
                    self.assertNotIn("_rs_clump_source", scene)
                    self.assertIn(streams.TAG, obj.data.attributes)
                    raise RuntimeError("own topology export failure")

                with self.assertRaisesRegex(RuntimeError, "topology export failure"):
                    topology.restore(path, scene, saved, export)
                self.assertEqual(path.read_bytes(), b"own destination")
                self.assertEqual(scene["_rs_clump_source"], "own reference")
                self.assertEqual(obj.data, mesh)
                self.assertEqual([item.name for item in Path(directory).iterdir()], ["own.glb"])
        finally:
            bpy.data.objects.remove(obj, do_unlink=True)
            bpy.data.meshes.remove(mesh)
            bpy.data.scenes.remove(scene)


if __name__ == "__main__":
    unittest.main(argv=[sys.argv[0]])
