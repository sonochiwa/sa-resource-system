"""Generated animation streams and guards, without game assets."""

import copy
import importlib
import sys
import struct
import unittest
from unittest import mock
from pathlib import Path

import bpy

sys.path.insert(0, str(Path(__file__).resolve().parent))
from blender_ped_parts import ADDON_MODULE
animation = importlib.import_module(ADDON_MODULE + ".animation_source")
channels = importlib.import_module(ADDON_MODULE + ".animation_channels")
timing = importlib.import_module(ADDON_MODULE + ".animation_timing")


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

    def test_partial_retention_keeps_only_unchanged_clip(self):
        scene = bpy.context.scene
        owners = []
        for name in ("own edited clip", "own untouched clip"):
            obj = bpy.data.objects.new(name, None)
            scene.collection.objects.link(obj)
            obj.keyframe_insert("location", frame=1)
            owners.append(obj)
        actions = [obj.animation_data.action for obj in owners]
        source = self.fixture()
        source["animations"] = [dict(source["animations"][0], name=action.name)
                                for action in actions]
        with mock.patch.object(animation.glb_file, "read", return_value=(source, b"own data")):
            animation.note("own.glb", scene)
        curve = actions[0].layers[0].strips[0].channelbags[0].fcurves[0]
        curve.keyframe_points[0].co.y += 1
        saved = animation.retained(scene)
        self.assertTrue(saved["partial"])
        self.assertEqual([clip["name"] for clip in saved["document"]["animations"]],
                         [actions[1].name])
        old_fps = scene.render.fps
        scene.render.fps += 1
        self.assertIsNone(animation.retained(scene))
        scene.render.fps = old_fps
        text = bpy.data.texts.get(scene[animation.SOURCE])
        del scene[animation.SOURCE]
        bpy.data.texts.remove(text)
        for obj, action in zip(owners, actions):
            bpy.data.objects.remove(obj, do_unlink=True)
            bpy.data.actions.remove(action)

    def test_partial_merge_preserves_exported_edits(self):
        source = self.fixture()
        edited = {"name": "edited", "channels": [], "samplers": [],
                  "extras": {"own edit": 42}}
        target = {"nodes": source["nodes"], "animations": [edited, {"name": "own"}]}
        result, _ = animation.merge(target, b"", source, b"own data", partial=True)
        self.assertEqual(result["animations"][0], edited)
        self.assertEqual(result["animations"][1]["extras"], source["animations"][0]["extras"])

    def test_channel_selection_excludes_edited_path(self):
        clip = self.fixture()["animations"][0]
        clip["channels"].append({"sampler": 0, "target": {"node": 0, "path": "rotation"}})
        before = {"metadata": "same", "paths": {"location": "original", "rotation": "same"}}
        current = {"metadata": "same", "paths": {"location": "edited", "rotation": "same"}}
        selected = channels.selected(clip, ["location", "rotation"], before, current)
        self.assertEqual([c["target"]["path"] for c in selected["channels"]], ["rotation"])
        current["metadata"] = "changed"
        self.assertIsNone(channels.selected(clip, ["location", "rotation"], before, current))

    def test_channel_merge_preserves_edited_sampler(self):
        original = self.fixture()["animations"][0]
        original["channels"].append({"sampler": 0, "target": {"node": 1, "path": "rotation"}})
        restored = copy.deepcopy(original)
        restored["channels"] = restored["channels"][1:]
        restored["samplers"][0]["extras"] = {"stored": 7}
        combined = channels.combine(original, restored)
        self.assertEqual(combined["channels"][0], original["channels"][0])
        self.assertEqual(combined["channels"][1]["sampler"], 1)
        self.assertEqual(combined["samplers"][0], original["samplers"][0])
        self.assertEqual(combined["samplers"][1], restored["samplers"][0])

    def timing_fixture(self):
        document = {"accessors": [], "bufferViews": [], "buffers": [{"byteLength": 0}]}
        binary = b""
        for rows in ([0., 1.], [0., 0.5, 1.], [10., 20., 30.], [1., 2.]):
            document["bufferViews"].append({"buffer": 0, "byteOffset": len(binary),
                                           "byteLength": len(rows) * 4})
            document["accessors"].append({"bufferView": len(document["bufferViews"]) - 1,
                                          "componentType": 5126, "type": "SCALAR",
                                          "count": len(rows)})
            binary += struct.pack("<" + "f" * len(rows), *rows)
        return document, binary

    def test_original_times_keep_edited_values(self):
        doc, binary = self.timing_fixture()
        original = {"input": 0, "output": 3, "extras": {"gtasa": {
            "start": 4, "storedTimes": [[0, 4.1]], "storedValues": [[0, 999]]}}}
        result, binary = timing.restore(doc, binary, {"input": 1, "output": 2}, original)
        self.assertEqual(result["input"], 0)
        self.assertEqual(timing.values(doc, binary, result["output"]), [(10.,), (30.,)])
        self.assertEqual(result["extras"]["gtasa"], {"start": 4, "storedTimes": [[0, 4.1]]})

    def test_missing_exported_time_keeps_current_sampler(self):
        doc, binary = self.timing_fixture()
        binary = struct.pack("<f", 0.25) + binary[4:]
        self.assertIsNone(timing.restore(doc, binary, {"input": 1, "output": 2},
                                        {"input": 0, "output": 3}))

    def test_changed_interpolation_disables_timing_reuse(self):
        doc, binary = self.timing_fixture()
        self.assertIsNone(timing.restore(doc, binary,
                                        {"input": 1, "output": 2, "interpolation": "STEP"},
                                        {"input": 0, "output": 3}))

    def test_unchanged_key_values_and_overrides_survive(self):
        doc, binary = self.timing_fixture()
        original = {"input": 0, "output": 3, "extras": {"gtasa": {
            "storedValues": [[0, 999], [1, 888]]}}}
        result, binary = timing.restore(doc, binary, {"input": 1, "output": 2},
                                        original, unchanged_frames=[0], rate=24)
        self.assertEqual(timing.values(doc, binary, result["output"]), [(1.,), (30.,)])
        self.assertEqual(result["extras"]["gtasa"]["storedValues"], [[0, 999]])

    def test_value_edit_does_not_change_time_fingerprint(self):
        key = [[1., 2.], [1., 2.], [1., 2.], "LINEAR", "AUTO", "AUTO", "AUTO", 0., 0., 0.]
        entry = ["own", False, 0., 0., [[1, "location", 0, "CONSTANT", False, [key]]], {}]
        before = channels.action_states([entry])["own"]
        edited = copy.deepcopy(entry)
        edited[4][0][5][0][0][1] = 3
        after = channels.action_states([edited])["own"]
        self.assertEqual(before["times"], after["times"])
        self.assertNotEqual(before["keys"], after["keys"])
        edited[4][0][5][0][0][0] = 2
        self.assertNotEqual(before["times"], channels.action_states([edited])["own"]["times"])


if __name__ == "__main__":
    unittest.main(argv=[sys.argv[0]])
