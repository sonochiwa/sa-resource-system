"""Mesh metadata lists against actual exported primitive and skin indices."""

import importlib
import json
import sys
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest import mock

import bpy

sys.path.insert(0, str(Path(__file__).resolve().parent))
from blender_ped_parts import ADDON_MODULE

editor, plan, data, templates = [importlib.import_module(ADDON_MODULE + "." + name)
    for name in ("mesh_indices", "mesh_export_plan", "gtasa_data", "templates")]


class MeshIndexTests(unittest.TestCase):
    def setUp(self):
        previous = bpy.context.scene
        category = bpy.context.window_manager.gtasa_category
        before = templates.snapshot()
        self.addCleanup(templates.rollback, bpy.context, previous, category, before)
        bpy.context.window.scene = bpy.data.scenes.new("own mesh index scene")
        self.mesh = bpy.data.meshes.new("own_mesh")
        self.mesh.from_pydata([(0, 0, 0), (1, 0, 0), (0, 1, 0), (1, 1, 0)], [], [(0, 1, 2), (1, 3, 2)])
        self.obj = bpy.data.objects.new("own_object", self.mesh)
        bpy.context.scene.collection.objects.link(self.obj)
        bpy.context.view_layer.objects.active = self.obj
        self.obj.select_set(True)
        for name in ("first", "second"):
            self.mesh.materials.append(bpy.data.materials.new(name))
        self.mesh.polygons[1].material_index = 1
        data.write(self.obj, {"role": "root", "drawDistance": 100.})
        bpy.context.window_manager.gtasa_category = "objects"

    def test_actual_export_derives_two_primitive_positions(self):
        description = plan.snapshot(bpy.context, self.mesh)
        self.assertEqual(description, {"primitive_count": 2, "joint_count": 0, "used": [], "joint_names": []})
        self.assertNotIn(plan.MARKER, self.mesh)
        editor.change(self.mesh, "materialSlots", "DERIVE", plan=description)
        self.assertEqual(data.get(self.mesh, ("materialSlots",)), [0, 1])
        editor.change(self.mesh, "materialSlots", "SWAP", index=0, value=1)
        self.assertEqual(data.get(self.mesh, ("materialSlots",)), [1, 0])
        editor.change(self.mesh, "materialSlots", "CHECK", plan=description)

    def test_material_permutation_is_atomic_and_siblings_survive(self):
        data.write(self.mesh, {"lit": False, "materialSlots": [2, 0, 1]})
        original = data.read(self.mesh)
        for action, index, value in (("SWAP", 0, 8), ("REMOVE", 0, 0), ("UP", 0, 0), ("DOWN", 2, 0)):
            with self.subTest(action=action), self.assertRaises(ValueError):
                editor.change(self.mesh, "materialSlots", action, index, value)
            self.assertEqual(data.read(self.mesh), original)
        editor.change(self.mesh, "materialSlots", "UP", index=1)
        self.assertEqual(data.get(self.mesh, ("materialSlots",)), [0, 2, 1])
        self.assertEqual(data.get(self.mesh, ("lit",)), False)
        editor.change(self.mesh, "materialSlots", "CLEAR")
        self.assertEqual(data.read(self.mesh), {"lit": False})

    def test_used_joint_indices_keep_required_weights_and_order(self):
        description = {"primitive_count": 1, "joint_count": 4, "used": [0, 2]}
        editor.change(self.mesh, "usedJoints", "DERIVE", plan=description)
        editor.change(self.mesh, "usedJoints", "ADD", value=3, plan=description)
        editor.change(self.mesh, "usedJoints", "UP", index=2)
        self.assertEqual(data.get(self.mesh, ("usedJoints",)), [0, 3, 2])
        original = data.read(self.mesh)
        with self.assertRaisesRegex(ValueError, "positive exported weight"):
            editor.change(self.mesh, "usedJoints", "REMOVE", index=0, plan=description)
        self.assertEqual(data.read(self.mesh), original)
        editor.change(self.mesh, "usedJoints", "REMOVE", index=1, plan=description)
        self.assertEqual(data.get(self.mesh, ("usedJoints",)), [0, 2])

    def test_invalid_duplicate_joint_and_wrong_primitive_count_fail(self):
        description = {"primitive_count": 2, "joint_count": 3, "used": [0]}
        for field, values in (("usedJoints", [0, 0]), ("usedJoints", [0, 3]),
                              ("usedJoints", [True]), ("materialSlots", [0]), ("materialSlots", [1, 1])):
            with self.subTest(values=values), self.assertRaises(ValueError):
                editor.validate(field, values, description)
        with self.assertRaisesRegex(ValueError, "skinned"):
            editor.change(self.mesh, "usedJoints", "DERIVE", plan={"primitive_count": 1, "joint_count": 0, "used": []})

    def test_export_failure_restores_preexisting_marker(self):
        self.mesh[plan.MARKER] = "existing source value"
        before = templates.snapshot()
        with mock.patch.object(plan.io_ops, "write_export", side_effect=RuntimeError("forced probe failure")):
            with self.assertRaisesRegex(RuntimeError, "forced"):
                plan.snapshot(bpy.context, self.mesh)
        self.assertEqual(self.mesh[plan.MARKER], "existing source value")
        self.assertEqual(templates.snapshot(), before)

    def test_operator_derivation_and_stale_dialog(self):
        self.assertEqual(bpy.ops.gtasa.mesh_indices(field="materialSlots", action="DERIVE"), {"FINISHED"})
        original = data.read(self.mesh)
        with self.assertRaisesRegex(RuntimeError, "changed while editing"):
            bpy.ops.gtasa.mesh_indices(field="materialSlots", action="SWAP", index=0, value=1, expected="[]")
        self.assertEqual(data.read(self.mesh), original)

    def test_reorder_after_add_does_not_read_a_missing_export_plan(self):
        data.write(self.mesh, {"usedJoints": [0, 31], "lit": False})
        reference = json.dumps(["bone_%d" % index for index in range(32)])
        with mock.patch.object(plan, "snapshot", side_effect=AssertionError("Unexpected export")):
            self.assertEqual(bpy.ops.gtasa.mesh_indices(field="usedJoints", action="UP",
                index=1, reference=reference), {"FINISHED"})
        self.assertEqual(data.read(self.mesh), {"usedJoints": [31, 0], "lit": False})

    def test_new_invocation_drops_previous_add_dialog_reference(self):
        execute = mock.Mock(return_value={"FINISHED"})
        operator = SimpleNamespace(action="CHECK", field="materialSlots",
                                   reference="previous mesh skin names", execute=execute)
        self.assertEqual(editor.GTASA_OT_mesh_indices.invoke(operator, bpy.context, None),
                         {"FINISHED"})
        self.assertEqual(operator.reference, "")
        execute.assert_called_once_with(bpy.context)

    def test_empty_lists_match_loader_defaults(self):
        description = {"primitive_count": 2, "joint_count": 3, "used": [0, 2]}
        editor.validate("materialSlots", [], description)
        editor.validate("usedJoints", [], description)
        data.put(self.mesh, ("usedJoints",), [])
        editor.change(self.mesh, "usedJoints", "ADD", value=1, plan=description)
        self.assertEqual(data.get(self.mesh, ("usedJoints",)), [0, 2, 1])

    def test_actual_skin_indices_include_small_positive_weight(self):
        armature = bpy.data.armatures.new("own index rig")
        rig = bpy.data.objects.new("own index rig", armature)
        bpy.context.scene.collection.objects.link(rig)
        bpy.context.view_layer.objects.active = rig
        rig.select_set(True)
        bpy.ops.object.mode_set(mode="EDIT")
        root = armature.edit_bones.new("root")
        root.head, root.tail = (0, 0, 0), (0, 0, 1)
        for name, point in (("weighted", (0, 0, 1)), ("unused", (0, 0, 2))):
            bone = armature.edit_bones.new(name)
            bone.head, bone.tail = point, (point[0], point[1], point[2] + 1)
            bone.parent = root
        bpy.ops.object.mode_set(mode="OBJECT")
        for name, bone_id in (("root", 0), ("weighted", 21), ("unused", 5)):
            data.write(armature.bones[name], {"boneId": bone_id})
        data.write(rig, {"role": "root"})
        data.write(self.obj, {})
        self.obj.parent = rig
        self.obj.modifiers.new("Armature", "ARMATURE").object = rig
        self.obj.vertex_groups.new(name="root").add(list(range(4)), 1., "REPLACE")
        self.obj.vertex_groups.new(name="weighted").add([0], .00001, "REPLACE")
        bpy.context.view_layer.objects.active = self.obj
        bpy.context.window_manager.gtasa_category = "peds"
        original = self.obj.data
        description = plan.snapshot(bpy.context, self.mesh)
        weighted = next(index for index, name in enumerate(description["joint_names"]) if "GTA id 21" in name)
        unused = next(index for index, name in enumerate(description["joint_names"]) if "GTA id 5" in name)
        self.assertIn(weighted, description["used"])
        self.assertNotIn(unused, description["used"])
        self.assertNotEqual(weighted, 21)
        editor.change(self.mesh, "usedJoints", "DERIVE", plan=description)
        self.assertEqual(self.obj.data, original)
        self.assertNotIn(plan.MARKER, self.mesh)


if __name__ == "__main__":
    result = unittest.TextTestRunner(verbosity=2).run(unittest.defaultTestLoader.loadTestsFromTestCase(MeshIndexTests))
    if not result.wasSuccessful():
        raise RuntimeError("Blender mesh index tests failed")
