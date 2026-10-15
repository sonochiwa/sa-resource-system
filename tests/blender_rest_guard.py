"""Check affine source rest edits without distributing game assets."""

import importlib
from pathlib import Path
import struct
import sys
import unittest

import bpy
from mathutils import Matrix
import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
from blender_ped_parts import ADDON_MODULE

guard = importlib.import_module(ADDON_MODULE + ".rest_guard")
edit = importlib.import_module(ADDON_MODULE + ".rest_edit")
shared = importlib.import_module(ADDON_MODULE + ".shared_faces")


class RestGuardTests(unittest.TestCase):
    def setUp(self):
        self.scene = bpy.data.scenes.new("own rest guard")
        self.previous = bpy.context.window.scene
        bpy.context.window.scene = self.scene
        self.mesh = bpy.data.meshes.new("own guard mesh")
        self.obj = bpy.data.objects.new("own guard object", self.mesh)
        self.data = bpy.data.armatures.new("own guard bones")
        self.rig = bpy.data.objects.new("own guard rig", self.data)
        for obj in (self.obj, self.rig):
            self.scene.collection.objects.link(obj)
        self.obj.modifiers.new("own bind", "ARMATURE").object = self.rig
        self.scene.view_layers[0].objects.active = self.rig
        self.rig.select_set(True)
        self.edit(lambda: self.data.edit_bones.new("own bone"))
        self.record = {"owner": self.obj.name, "skin": 0}
        self.document = {"nodes": [{"scale": [-1, 1, 1]}], "skins": [{"joints": [0]}]}

    def tearDown(self):
        bpy.context.window.scene = self.previous
        bpy.data.scenes.remove(self.scene)
        bpy.data.objects.remove(self.obj, do_unlink=True)
        bpy.data.objects.remove(self.rig, do_unlink=True)
        bpy.data.meshes.remove(self.mesh)
        bpy.data.armatures.remove(self.data)

    def edit(self, change):
        bpy.ops.object.mode_set(mode="EDIT")
        try:
            change()
            for bone in self.data.edit_bones:
                if bone.length == 0:
                    bone.tail.y = bone.head.y + 1
        finally:
            bpy.ops.object.mode_set(mode="OBJECT")

    def saved(self):
        return {"rest_rig": guard.note(self.scene, self.document, b"", self.record)}

    def test_rigid_rotation_and_translation_are_representable(self):
        matrix = Matrix.Translation((1, 2, 3)) @ Matrix.Rotation(.4, 4, "X")
        self.assertFalse(guard.affine(list(np.asarray(matrix).T.flat)))
        self.document["nodes"] = [{}]
        self.assertIsNone(guard.note(self.scene, self.document, b"", self.record))

    def test_reflection_shear_and_scale_are_unsafe(self):
        for matrix in (np.diag([-1, 1, 1, 1]), np.diag([2, 1, 1, 1]),
                       np.array([[1, .2, 0, 0], [0, 1, 0, 0], [0, 0, 1, 0], [0, 0, 0, 1]])):
            self.document["nodes"] = [{"matrix": list(matrix.T.flat)}]
            self.assertIsNotNone(guard.note(self.scene, self.document, b"", self.record))

    def test_unsafe_inverse_bind_is_detected_without_node_scale(self):
        self.document.update({"nodes": [{}], "buffers": [{"byteLength": 0}],
                              "accessors": [], "bufferViews": []})
        binary = bytearray()
        matrix = np.diag([-1, 1, 1, 1])
        index = shared._add_accessor(self.document, binary,
            {"componentType": 5126, "type": "MAT4"}, [struct.pack("<16f", *matrix.T.flat)])
        self.document["skins"][0]["inverseBindMatrices"] = index
        self.assertIsNotNone(guard.note(self.scene, self.document, binary, self.record))

    def test_unchanged_rest_and_pose_changes_are_allowed(self):
        saved = self.saved()
        self.rig.pose.bones[0].location.x += 1
        guard.check(self.scene, saved)

    def test_moved_rest_bone_is_rejected_without_reverting_edit(self):
        saved = self.saved()
        self.edit(lambda: setattr(self.data.edit_bones[0].head, "x", .1))
        with self.assertRaisesRegex(ValueError, "changed rest bones"):
            guard.check(self.scene, saved)
        self.assertAlmostEqual(self.data.bones[0].head_local.x, .1)

    def test_added_bone_is_rejected(self):
        saved = self.saved()
        self.edit(lambda: self.data.edit_bones.new("own added bone"))
        with self.assertRaisesRegex(ValueError, "changed rest bones"):
            guard.check(self.scene, saved)

    def test_object_rename_and_bone_display_length_are_allowed(self):
        saved = self.saved()
        self.rig.name += " renamed"
        self.edit(lambda: setattr(self.data.edit_bones[0], "length", 2))
        guard.check(self.scene, saved)

    def test_reparenting_bones_is_rejected(self):
        self.edit(lambda: self.data.edit_bones.new("own second bone"))
        saved = self.saved()
        self.edit(lambda: setattr(self.data.edit_bones[1], "parent", self.data.edit_bones[0]))
        with self.assertRaisesRegex(ValueError, "changed rest bones"):
            guard.check(self.scene, saved)

    def test_removed_binding_is_rejected(self):
        saved = self.saved()
        self.obj.modifiers.clear()
        with self.assertRaisesRegex(ValueError, "changed rest bones"):
            guard.check(self.scene, saved)

    def test_legacy_and_rigid_records_keep_existing_behavior(self):
        guard.check(self.scene, {})
        self.assertIsNone(guard.note(self.scene, self.document, b"", None))
        self.record["skin"] = None
        self.assertIsNone(guard.note(self.scene, self.document, b"", self.record))

    def test_baseline_failure_restores_rig_pose_selection_and_data(self):
        saved = guard.snapshot(self.rig)
        lengths = {bone.name: bone.length for bone in self.rig.data.bones}
        self.edit(lambda: setattr(self.data.edit_bones[0].head, "x", .1))
        current = guard.snapshot(self.rig)
        original = self.rig.data
        count = len(bpy.data.armatures)
        self.rig.pose.bones[0].location.x = .2
        self.rig.pose.bones[0].rotation_mode = "XYZ"
        self.rig.pose.bones[0].rotation_euler = (10, -6, 7)
        euler = tuple(self.rig.pose.bones[0].rotation_euler)
        pose = self.rig.pose.bones[0].matrix_basis.copy()
        active = bpy.context.view_layer.objects.active
        selected = list(bpy.context.selected_objects)
        with self.assertRaisesRegex(RuntimeError, "own failure"):
            with edit.baseline({"rig": self.rig, "bones": saved, "lengths": lengths}):
                self.assertNotEqual(self.rig.data, original)
                raise RuntimeError("own failure")
        self.assertEqual(self.rig.data, original)
        self.assertEqual(guard.snapshot(self.rig), current)
        self.assertEqual(self.rig.pose.bones[0].matrix_basis, pose)
        self.assertEqual(tuple(self.rig.pose.bones[0].rotation_euler), euler)
        self.assertEqual(len(bpy.data.armatures), count)
        self.assertEqual(bpy.context.view_layer.objects.active, active)
        self.assertEqual(list(bpy.context.selected_objects), selected)

    def test_changed_bone_set_refuses_rest_transfer(self):
        self.record["affine"] = {"names": ["own bone"], "binds": [list(map(list, Matrix.Identity(4)))]}
        saved = {"positions": self.record, "rig_edit": edit.note(self.scene, self.record)}
        self.edit(lambda: self.data.edit_bones.new("own extra bone"))
        self.assertTrue(edit.changed(self.scene, saved))
        self.assertIsNone(edit.eligible(self.scene, saved))

    def test_raw_rest_geometry_roundtrip_preserves_original_basis(self):
        def shape():
            bone = self.data.edit_bones[0]
            bone.head, bone.tail, bone.roll = (.013, -.027, .031), (.127, .683, -.197), .547
        self.edit(shape)
        saved = guard.snapshot(self.rig)
        raw = edit.geometry(self.rig)
        self.assertEqual(guard.snapshot(self.rig), saved)
        self.edit(lambda: setattr(self.data.edit_bones[0].head, "x", .3))
        current = guard.snapshot(self.rig)
        with edit.baseline({"rig": self.rig, "geometry": raw}):
            actual = guard.snapshot(self.rig)
            np.testing.assert_allclose(actual["own bone"]["matrix"], saved["own bone"]["matrix"], atol=3e-7)
        self.assertEqual(guard.snapshot(self.rig), current)


if __name__ == "__main__":
    unittest.main(argv=[sys.argv[0]])
