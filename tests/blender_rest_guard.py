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


if __name__ == "__main__":
    unittest.main(argv=[sys.argv[0]])
