"""Vehicle mesh binding and damage preparation with generated geometry."""

import importlib
import sys
import unittest
from pathlib import Path
from unittest import mock

import bpy
from mathutils import Matrix, Vector

sys.path.insert(0, str(Path(__file__).resolve().parent))
from blender_vehicle_authoring import VehicleAuthoringTests, authoring, data, templates
from blender_ped_parts import ADDON_MODULE

members = importlib.import_module(ADDON_MODULE + ".vehicle_members")


class VehicleMemberTests(unittest.TestCase):
    setUp = VehicleAuthoringTests.setUp
    table = VehicleAuthoringTests.table

    def pivot(self, key="door_lf_dummy"):
        table = self.table()
        return authoring.add_component(bpy.context, key, table)

    def mesh(self, name="own body"):
        mesh = bpy.data.meshes.new(name)
        mesh.from_pydata([(0, 0, 0), (1, 0, 0), (0, 1, 0)], [], [(0, 1, 2)])
        obj = bpy.data.objects.new(name, mesh)
        self.scene.collection.objects.link(obj)
        return obj

    def test_binding_bakes_world_geometry_without_changing_shared_users(self):
        pivot = self.pivot()
        pivot.matrix_world = Matrix.Translation((2, 3, 4)) @ Matrix.Diagonal((2., 3., 4., 1.))
        obj = self.mesh()
        obj.location = (4, 5, 6)
        obj.scale.x = -1
        obj.delta_location.x = .2
        shared = obj.data
        other = bpy.data.objects.new("other mesh user", shared)
        self.scene.collection.objects.link(other)
        bpy.context.view_layer.update()
        world = [obj.matrix_world @ vertex.co for vertex in obj.data.vertices]
        self.assertEqual(members.attach(bpy.context, [obj], pivot.name, "ok", "FULL"), 1)
        self.assertEqual(obj.parent, pivot)
        self.assertEqual(obj.matrix_local, Matrix.Identity(4))
        self.assertEqual(data.get(obj, ("state",)), "ok")
        self.assertEqual(other.data, shared)
        self.assertNotEqual(obj.data, shared)
        for vertex, value in zip(obj.data.vertices, world):
            self.assertLess((obj.matrix_world @ vertex.co - value).length, 2e-6)

    def test_dummies_and_nondamageable_parts_rejected(self):
        table = self.table()
        dummy = authoring.add_component(bpy.context, "headlights", table)
        obj = self.mesh()
        with self.assertRaisesRegex(ValueError, "dummy"):
            members.attach(bpy.context, [obj], dummy.name)
        pivot = self.pivot("wheel_rf_dummy")
        with self.assertRaisesRegex(ValueError, "does not damage"):
            members.attach(bpy.context, [obj], pivot.name, "damaged")

    def test_invalid_second_target_prevents_batch_changes(self):
        pivot = self.pivot()
        obj, second = self.mesh(), self.mesh("invalid target")
        data.write(second, {"role": "chassis"})
        original = obj.data
        before = templates.snapshot()
        with self.assertRaisesRegex(ValueError, "without a component"):
            members.attach(bpy.context, [obj, second], pivot.name)
        self.assertEqual(obj.data, original)
        self.assertIsNone(obj.parent)
        self.assertEqual(templates.snapshot(), before)

    def test_attach_failure_restores_mesh_parents_metadata_and_delta(self):
        pivot = self.pivot()
        obj, second = self.mesh(), self.mesh("second target")
        obj.delta_location = (.01, .02, .03)
        original = obj.data
        saved = members.snapshot(obj)
        before = templates.snapshot()
        attach = members.attach_one
        calls = []
        def fail(*args):
            attach(*args)
            calls.append(args[0])
            if len(calls) == 2:
                raise RuntimeError("forced member failure")
        with mock.patch.object(members, "attach_one", side_effect=fail):
            with self.assertRaisesRegex(RuntimeError, "forced"):
                members.attach(bpy.context, [obj, second], pivot.name, "ok")
        self.assertEqual(obj.data, original)
        self.assertEqual(members.snapshot(obj), saved)
        self.assertEqual(templates.snapshot(), before)

    def test_damage_geometry_is_independent_and_source_is_hidden(self):
        pivot = self.pivot()
        obj = self.mesh()
        members.attach(bpy.context, [obj], pivot.name)
        original = [tuple(vertex.co) for vertex in obj.data.vertices]
        damaged = members.damage_pair(bpy.context, [obj])[0]
        self.assertEqual(data.get(obj, ("state",)), "ok")
        self.assertEqual(data.get(damaged, ("state",)), "damaged")
        self.assertTrue(obj.hide_get())
        self.assertFalse(damaged.hide_get())
        self.assertEqual(damaged.parent, pivot)
        self.assertNotEqual(damaged.data, obj.data)
        damaged.data.vertices[0].co.x += 1
        self.assertEqual([tuple(vertex.co) for vertex in obj.data.vertices], original)
        with self.assertRaisesRegex(ValueError, "already has damaged"):
            members.damage_pair(bpy.context, [obj])

    def test_role_mesh_damage_variants_and_detail_levels(self):
        pivot = self.pivot()
        obj = self.mesh()
        obj.parent = self.root
        data.write(obj, data.read(pivot))
        bpy.data.objects.remove(pivot, do_unlink=True)
        damaged = members.damage_pair(bpy.context, [obj])[0]
        self.assertEqual(data.get(damaged, ("role",)), "door")
        self.assertEqual(data.get(damaged, ("side",)), "lf")
        low = self.mesh("low detail")
        members.attach(bpy.context, [low], obj.name, "ok", "vlo")
        low_damaged = members.damage_pair(bpy.context, [low])[0]
        self.assertEqual(data.get(low_damaged, ("lod",)), "vlo")

    def test_damage_failure_restores_tags_visibility_and_created_data(self):
        pivot = self.pivot()
        obj, second = self.mesh(), self.mesh("second body")
        members.attach(bpy.context, [obj, second], pivot.name)
        before = templates.snapshot()
        write = data.write
        calls = []
        def fail(owner, values):
            calls.append(owner)
            if len(calls) == 4:
                raise RuntimeError("forced damage failure")
            write(owner, values)
        with mock.patch.object(data, "write", side_effect=fail):
            with self.assertRaisesRegex(RuntimeError, "forced"):
                members.damage_pair(bpy.context, [obj, second])
        self.assertNotIn(data.KEY, obj)
        self.assertNotIn(data.KEY, second)
        self.assertFalse(obj.hide_get())
        self.assertEqual(templates.snapshot(), before)

    def test_attach_operator_and_damage_operator_select_copy(self):
        pivot = self.pivot()
        obj = self.mesh()
        for item in self.scene.objects:
            item.select_set(False)
        obj.select_set(True)
        bpy.context.view_layer.objects.active = obj
        self.assertEqual(bpy.ops.gtasa.attach_vehicle_members(pivot=pivot.name), {"FINISHED"})
        self.assertEqual(bpy.ops.gtasa.vehicle_damage_pair(), {"FINISHED"})
        self.assertEqual(data.get(bpy.context.object, ("state",)), "damaged")
        self.assertEqual(len(bpy.context.selected_objects), 1)

    def test_unselected_child_keeps_world_transform(self):
        pivot = self.pivot()
        obj = self.mesh()
        obj.location = (3, 4, 5)
        child = self.mesh("unselected child")
        child.parent = obj
        child.location = (.1, .2, .3)
        bpy.context.view_layer.update()
        before = child.matrix_world.copy()
        members.attach(bpy.context, [obj], pivot.name)
        self.assertEqual(child.matrix_world, before)

    def test_selected_parent_child_damage_hierarchy_is_copied(self):
        pivot = self.pivot()
        obj, child = self.mesh(), self.mesh("child member")
        obj.parent = pivot
        child.parent = obj
        child.location.x = .2
        bpy.context.view_layer.update()
        before = child.matrix_world.copy()
        copies = members.damage_pair(bpy.context, [obj, child])
        self.assertEqual(copies[1].parent, copies[0])
        self.assertEqual(copies[1].matrix_world, before)

    def test_nonuniform_mirror_keeps_corner_uv_and_world_normals(self):
        pivot = self.pivot()
        pivot.scale = (.5, 3, 4)
        obj = self.mesh()
        obj.scale = (-1, 2, 3)
        uv = obj.data.uv_layers.new(name="UVMap")
        for item, coordinate in zip(uv.data, ((0, 0), (1, 0), (0, 1))):
            item.uv = coordinate
        obj.data.normals_split_custom_set([Vector((.1 * i, .2, 1)).normalized() for i in range(3)])
        bpy.context.view_layer.update()
        expected = {loop.vertex_index: (obj.matrix_world.inverted().transposed().to_3x3() @ normal.vector).normalized()
                    for loop, normal in zip(obj.data.loops, obj.data.corner_normals)}
        members.attach(bpy.context, [obj], pivot.name)
        canonical = obj.data.copy()
        self.addCleanup(bpy.data.meshes.remove, canonical)
        to_local = obj.matrix_world.transposed().to_3x3()
        canonical.normals_split_custom_set([(to_local @ expected[loop.vertex_index]).normalized()
                                           for loop in canonical.loops])
        represented = [item.vector.copy() for item in canonical.corner_normals]
        for loop, normal, reference, item in zip(obj.data.loops, obj.data.corner_normals, represented,
                                                obj.data.uv_layers[0].data):
            world = (obj.matrix_world.inverted().transposed().to_3x3() @ normal.vector).normalized()
            reference_world = (obj.matrix_world.inverted().transposed().to_3x3() @ reference).normalized()
            self.assertLess((world - reference_world).length, 1e-6)
            self.assertEqual(tuple(item.uv), ((0, 0), (1, 0), (0, 1))[loop.vertex_index])
        self.assertNotIn("_rs_bake_corner", obj.data.attributes)

    def test_mesh_copy_failure_removes_unlinked_object(self):
        pivot = self.pivot()
        obj = self.mesh()
        members.attach(bpy.context, [obj], pivot.name)
        before = templates.snapshot()
        with mock.patch.object(members, "copy_mesh", side_effect=RuntimeError("forced copy failure")):
            with self.assertRaisesRegex(RuntimeError, "forced copy"):
                members.damage_pair(bpy.context, [obj])
        self.assertEqual(templates.snapshot(), before)
        self.assertNotIn(data.KEY, obj)


if __name__ == "__main__":
    result = unittest.TextTestRunner(verbosity=2).run(
        unittest.defaultTestLoader.loadTestsFromTestCase(VehicleMemberTests))
    if not result.wasSuccessful():
        raise RuntimeError("Blender vehicle member tests failed")
