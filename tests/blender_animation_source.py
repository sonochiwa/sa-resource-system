"""Generated animation streams and guards, without game assets."""

import copy
import importlib
import sys
import unittest
from pathlib import Path

import bpy

sys.path.insert(0, str(Path(__file__).resolve().parent))
from blender_ped_parts import ADDON_MODULE
animation = importlib.import_module(ADDON_MODULE + ".animation_source")


class AnimationSourceTests(unittest.TestCase):
    def fixture(self):
        return {"nodes": [{"name": "original", "extras": {"gtasa": {"boneId": 3}}}],
                "accessors": [{"bufferView": 0, "componentType": 5126,
                               "count": 1, "type": "SCALAR"}],
                "bufferViews": [{"buffer": 0, "byteOffset": 4, "byteLength": 4}],
                "animations": [{"name": "own", "extras": {"gtasa": {"flag": 7}},
                                "channels": [{"sampler": 0,
                                              "target": {"node": 0, "path": "translation"}}],
                                "samplers": [{"input": 0, "output": 0}]}]}

    def test_node_remap_offsets_and_metadata(self):
        source = self.fixture()
        untouched = copy.deepcopy(source)
        target = {"nodes": [{"name": "other"},
                            {"name": "renamed", "extras": {"gtasa": {"boneId": 3}}}]}
        result, binary = animation.merge(target, b"abc", source, b"own data")
        self.assertEqual(binary, b"abc\0own data")
        self.assertEqual(result["animations"][0]["channels"][0]["target"]["node"], 1)
        self.assertEqual(result["animations"][0]["extras"], source["animations"][0]["extras"])
        self.assertEqual(result["bufferViews"][0]["byteOffset"], 8)
        self.assertEqual(len(result["accessors"]), 1)
        self.assertEqual(source, untouched)

    def test_ambiguous_binding_rejected(self):
        source = self.fixture()
        with self.assertRaisesRegex(ValueError, "unique"):
            animation.merge({"nodes": source["nodes"] * 2}, b"", source, b"own data")

    def test_missing_binding_rejected(self):
        with self.assertRaisesRegex(ValueError, "unique"):
            animation.merge({"nodes": []}, b"", self.fixture(), b"own data")

    def test_sparse_source_rejected(self):
        source = self.fixture()
        source["accessors"][0]["sparse"] = {}
        with self.assertRaisesRegex(ValueError, "dense"):
            animation.merge({"nodes": source["nodes"]}, b"", source, b"own data")

    def test_curve_edit_changes_fingerprint(self):
        scene = bpy.context.scene
        obj = bpy.data.objects.new("own animation guard", None)
        scene.collection.objects.link(obj)
        obj.location.x = 1
        obj.keyframe_insert("location", frame=1)
        before = animation.fingerprint(scene)
        curve = obj.animation_data.action.layers[0].strips[0].channelbags[0].fcurves[0]
        curve.keyframe_points[0].co.y += 0.5
        self.assertNotEqual(animation.fingerprint(scene), before)
        bpy.data.objects.remove(obj, do_unlink=True)

    def test_constraint_disables_source_reuse(self):
        obj = bpy.data.objects.new("own constraint guard", None)
        bpy.context.scene.collection.objects.link(obj)
        obj.constraints.new("COPY_LOCATION")
        self.assertIsNone(animation.fingerprint(bpy.context.scene))
        bpy.data.objects.remove(obj, do_unlink=True)

    def test_curve_modifier_disables_source_reuse(self):
        obj = bpy.data.objects.new("own modifier guard", None)
        bpy.context.scene.collection.objects.link(obj)
        obj.keyframe_insert("location", frame=1)
        action = obj.animation_data.action
        curve = action.layers[0].strips[0].channelbags[0].fcurves[0]
        curve.modifiers.new("NOISE")
        self.assertIsNone(animation.fingerprint(bpy.context.scene))
        bpy.data.objects.remove(obj, do_unlink=True)
        bpy.data.actions.remove(action)

    def test_timing_change_changes_fingerprint(self):
        scene = bpy.context.scene
        original = scene.render.fps
        before = animation.fingerprint(scene)
        scene.render.fps = original + 1
        self.assertNotEqual(animation.fingerprint(scene), before)
        scene.render.fps = original


if __name__ == "__main__":
    unittest.main(argv=[sys.argv[0]])
