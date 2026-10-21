"""Several rigid parts retain source buffers under checked position edits."""

import copy
import importlib
import json
from pathlib import Path
import struct
import sys
import unittest

import bpy

sys.path.insert(0, str(Path(__file__).resolve().parent))
import blender_clump_source as fixtures

rigid = importlib.import_module(fixtures.ADDON_MODULE + ".rigid_positions")
data = importlib.import_module(fixtures.ADDON_MODULE + ".gtasa_data")


class RigidPositionsTests(unittest.TestCase):
    setUp = fixtures.ClumpSourceTests.setUp

    def model(self, coincident=False, modes=(4, 4)):
        original_scene = bpy.context.window.scene
        self.addCleanup(lambda: setattr(bpy.context.window, "scene", original_scene))
        bpy.context.window.scene = self.scene
        document = {"asset": {"version": "2.0"}, "buffers": [{"byteLength": 0}],
                    "bufferViews": [], "accessors": [], "meshes": [],
                    "nodes": [{"name": "own root", "children": [2, 1], "extras": {
                        "gtasa": {"role": "root", "vehicleType": "trailer", "legacyId": 435,
                                  "wheels": {"model": None}}}}],
                    "scenes": [{"nodes": [0]}], "scene": 0}
        binary = bytearray()

        def accessor(rows, kind, component, fmt):
            offset = len(binary)
            for row in rows:
                binary.extend(struct.pack(fmt, *row))
            index = len(document["accessors"])
            document["bufferViews"].append({"buffer": 0, "byteOffset": offset,
                                             "byteLength": len(binary) - offset})
            document["accessors"].append({"bufferView": index, "componentType": component,
                                           "count": len(rows), "type": kind})
            return index

        for name, mode in zip(("own_near", "own_far"), modes):
            points = [(0., 0., 0.), (1., 0., 0.), (0., 1., 0.)]
            normals = [(0., 0., 1.)] * 3
            indices = [(0,), (1,), (2,)]
            if mode != 4:
                points.append((1., 1., 0.))
                normals.append((0., 0., 1.))
                indices = [(i,) for i in ((0, 1, 2, 3) if mode == 5 else (0, 1, 3, 2))]
            if coincident and name == "own_near":
                points.append((0., 0., 0.))
                normals.append((0., 0., -1.))
                indices.extend([(3,), (2,), (1,)])
            position = accessor(points, "VEC3", 5126, "<3f")
            normal = accessor(normals, "VEC3", 5126, "<3f")
            triangles = accessor(indices, "SCALAR", 5123, "<H")
            while len(binary) % 4:
                binary.append(0)
            document["meshes"].append({"primitives": [{"mode": mode, "attributes": {
                "POSITION": position, "NORMAL": normal}, "indices": triangles}]})
            document["nodes"].append({"name": name, "mesh": len(document["meshes"]) - 1,
                                       "translation": [0, 0, 2] if name == "own_far" else [0, 0, 0]})
        document["buffers"][0]["byteLength"] = len(binary)
        fixtures.glb.write(self.path, document, binary)
        objects, meshes, texts = set(bpy.data.objects), set(bpy.data.meshes), set(bpy.data.texts)

        def cleanup():
            for obj in set(bpy.data.objects) - objects:
                bpy.data.objects.remove(obj, do_unlink=True)
            for mesh in set(bpy.data.meshes) - meshes:
                bpy.data.meshes.remove(mesh)
            for text in set(bpy.data.texts) - texts:
                bpy.data.texts.remove(text)

        self.addCleanup(cleanup)
        self.assertEqual(bpy.ops.import_scene.gtasa_glb(filepath=str(self.path)), {"FINISHED"})
        saved = json.loads(bpy.data.texts[self.scene[fixtures.clump.SOURCE]].as_string())
        self.assertEqual(len(saved.get("rigid_positions", [])), 2)
        return document, binary, saved

    def edited(self):
        return self.scene.objects["own_near"]

    def export(self, path):
        return bpy.ops.export_scene.gtasa_glb(filepath=str(path), validate=False), ()

    def test_one_part_edit_keeps_other_parts_and_source_order(self):
        expected, binary, _ = self.model()
        self.edited().data.vertices[0].co.x = .5
        output = Path(self.temp.name) / "rigid.glb"
        self.assertEqual(self.export(output)[0], {"FINISHED"})
        actual, actual_binary = fixtures.glb.read(output)
        expected = copy.deepcopy(expected)
        expected["accessors"][0].update(min=[0., 0., 0.], max=[1., 1., 0.])
        changed = bytearray(binary)
        struct.pack_into("<f", changed, 0, .5)
        self.assertEqual(actual, expected)
        self.assertEqual(actual_binary, changed)

    def test_identity_composes_with_several_part_edits_after_save(self):
        expected, binary, _ = self.model()
        root = self.scene.objects["own root"]
        current = data.read(root)
        current.pop("legacyId")
        current["basedOn"] = "vehicles/own_reference"
        data.write(root, current)
        self.edited().data.vertices[0].co.x = .5
        self.scene.objects["own_far"].data.vertices[0].co.x = .25
        bpy.ops.wm.save_as_mainfile(filepath=str(Path(self.temp.name) / "rigid.blend"))
        output = Path(self.temp.name) / "identity.glb"
        self.assertEqual(self.export(output)[0], {"FINISHED"})
        actual, actual_binary = fixtures.glb.read(output)
        expected["nodes"][0]["extras"]["gtasa"] = current
        for index in (0, 3):
            expected["accessors"][index].update(min=[0., 0., 0.], max=[1., 1., 0.])
        changed = bytearray(binary)
        struct.pack_into("<f", changed, 0, .5)
        offset = expected["bufferViews"][3]["byteOffset"]
        struct.pack_into("<f", changed, offset, .25)
        self.assertEqual(actual, expected)
        self.assertEqual(actual_binary, changed)

    def test_strip_and_fan_indices_keep_the_original_mode_and_order(self):
        expected, binary, _ = self.model(modes=(5, 6))
        self.edited().data.vertices[0].co.x = .25
        output = Path(self.temp.name) / "strip.glb"
        self.assertEqual(self.export(output)[0], {"FINISHED"})
        actual, actual_binary = fixtures.glb.read(output)
        changed = bytearray(binary)
        struct.pack_into("<f", changed, 0, .25)
        self.assertEqual(actual["meshes"], expected["meshes"])
        self.assertEqual(actual["nodes"], expected["nodes"])
        self.assertEqual(actual_binary, changed)

    def test_conflicting_coincident_points_use_regular_export(self):
        _, _, saved = self.model(coincident=True)
        obj = self.edited()
        same = [v for v in obj.data.vertices if tuple(v.co) == (0., 0., 0.)]
        self.assertEqual(len(same), 2)
        same[0].co.x = .5
        self.assertIsNone(rigid.deltas(self.scene, saved["rigid_positions"]))
        self.assertFalse(rigid.restore(self.path, self.scene, saved, self.export))

    def test_shading_change_does_not_restore_stale_normals(self):
        _, _, saved = self.model()
        obj = self.edited()
        obj.data.vertices[0].co.x = .5
        obj.data.polygons[0].use_smooth = not obj.data.polygons[0].use_smooth
        self.assertFalse(rigid.restore(self.path, self.scene, saved, self.export))

    def test_vertex_identity_change_does_not_guess_mapping(self):
        _, _, saved = self.model()
        obj = self.edited()
        obj.data.attributes[rigid.vertex_identity.NAME].data[0].value = 1
        self.assertFalse(rigid.restore(self.path, self.scene, saved, self.export))

    def test_failed_baseline_export_restores_scene_and_file(self):
        _, _, saved = self.model()
        obj = self.edited()
        obj.data.vertices[0].co.x = .5
        reference = self.scene[fixtures.clump.SOURCE]
        raw = self.path.read_bytes()

        def fail(_):
            raise RuntimeError("own baseline failure")

        with self.assertRaisesRegex(RuntimeError, "baseline failure"):
            rigid.restore(self.path, self.scene, saved, fail)
        self.assertEqual(obj.data.vertices[0].co.x, .5)
        self.assertEqual(self.scene[fixtures.clump.SOURCE], reference)
        self.assertEqual(self.path.read_bytes(), raw)


if __name__ == "__main__":
    unittest.main(argv=[sys.argv[0]])
