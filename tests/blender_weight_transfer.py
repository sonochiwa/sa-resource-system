"""Checked surface weight transfer using generated meshes, without game assets."""

import importlib
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

import bpy
from mathutils import Matrix, Vector

sys.path.insert(0, str(Path(__file__).resolve().parent))
from blender_ped_parts import ADDON_MODULE, ROOT, make_rig, make_part

transfer, data, templates, clothing_create = [importlib.import_module(ADDON_MODULE + "." + name)
    for name in ("weight_transfer", "gtasa_data", "templates", "clothing_create")]


class WeightTransferTests(unittest.TestCase):
    def setUp(self):
        previous = bpy.context.scene
        self.before = templates.snapshot()
        self.category = bpy.context.window_manager.gtasa_category
        self.addCleanup(templates.rollback, bpy.context, previous, self.category, self.before)
        self.scene = bpy.data.scenes.new("weight transfer test")
        bpy.context.window.scene = self.scene
        self.rig = make_rig(self.scene)
        self.source = make_part(self.scene, self.rig, "weighted reference")
        self.source.vertex_groups.clear()
        for index in range(3):
            self.source.vertex_groups.new(name="bone_%d" % index).add([index], 1., "REPLACE")
        self.target = self.mesh("own garment")
        bpy.context.window_manager.gtasa_category = "peds"
        folder = tempfile.TemporaryDirectory(prefix="rs_weight_transfer_")
        self.addCleanup(folder.cleanup)
        self.path = Path(folder.name) / "peds" / "own_ped.glb"
        self.path.parent.mkdir()

    def mesh(self, name):
        mesh = bpy.data.meshes.new(name)
        mesh.from_pydata([(.25, .25, .02), (.5, .25, .02), (.25, .5, .02)], [], [(0, 1, 2)])
        obj = bpy.data.objects.new(name, mesh)
        self.scene.collection.objects.link(obj)
        return obj

    def weights(self, obj, vertex=0):
        groups = {group.index: group.name for group in obj.vertex_groups}
        return {groups[value.group]: value.weight for value in obj.data.vertices[vertex].groups}

    def test_surface_interpolation_preserves_placement_and_export_validates(self):
        original_data = self.target.data
        before = [self.target.matrix_world @ v.co for v in self.target.data.vertices]
        stats = transfer.transfer(bpy.context, [self.target], self.source)
        self.assertEqual(stats["vertices"], 3)
        self.assertEqual(stats["limited_vertices"], 0)
        self.assertNotEqual(self.target.data, original_data)
        self.assertEqual(self.target.modifiers[0].object, self.rig)
        for value, expected in zip(self.target.data.vertices, before):
            self.assertLess((self.target.matrix_world @ value.co - expected).length, 1e-6)
        expected = {"bone_0": .5, "bone_1": .25, "bone_2": .25}
        for name, weight in expected.items():
            self.assertAlmostEqual(self.weights(self.target)[name], weight, places=6)
        self.assertEqual(self.weights(self.source), {"bone_0": 1.})
        self.assertEqual(bpy.ops.export_scene.gtasa_glb(filepath=str(self.path), validate=False), {"FINISHED"})
        result = subprocess.run([str(ROOT / "build/ResourceConverter.exe"), "validate", str(self.path)],
                                capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_shared_mesh_and_non_bone_groups_are_preserved(self):
        shared = self.target.data
        other = bpy.data.objects.new("other shared user", shared)
        self.scene.collection.objects.link(other)
        self.target.vertex_groups.new(name="artist mask").add([0, 1, 2], .2, "REPLACE")
        original = [tuple(v.co) for v in shared.vertices]
        transfer.transfer(bpy.context, [self.target], self.source)
        self.assertEqual(other.data, shared)
        self.assertEqual([tuple(v.co) for v in shared.vertices], original)
        self.assertAlmostEqual(self.weights(self.target)["artist mask"], .2)

    def test_distance_failure_prevents_the_entire_batch(self):
        far = self.mesh("far mesh")
        far.location.z = 10
        before = templates.snapshot()
        original = self.target.data
        with self.assertRaisesRegex(ValueError, "farther than"):
            transfer.transfer(bpy.context, [self.target, far], self.source)
        self.assertEqual(self.target.data, original)
        self.assertFalse(self.target.modifiers)
        self.assertFalse(self.target.vertex_groups)
        self.assertEqual(templates.snapshot(), before)

    def test_second_attach_failure_rolls_back_mesh_groups_and_transforms(self):
        second = self.mesh("second garment")
        original_meshes = [obj.data for obj in (self.target, second)]
        self.target.vertex_groups.new(name="artist mask").add([0, 1, 2], .3, "REPLACE")
        before = templates.snapshot()
        original_attach = transfer.attach
        calls = []
        def fail(*args):
            original_attach(*args)
            calls.append(args[0])
            if len(calls) == 2:
                raise RuntimeError("forced attach failure")
        with mock.patch.object(transfer, "attach", side_effect=fail):
            with self.assertRaisesRegex(RuntimeError, "forced attach failure"):
                transfer.transfer(bpy.context, [self.target, second], self.source)
        self.assertEqual([obj.data for obj in (self.target, second)], original_meshes)
        self.assertFalse(self.target.modifiers)
        self.assertFalse(second.modifiers)
        self.assertEqual([g.name for g in self.target.vertex_groups], ["artist mask"])
        self.assertAlmostEqual(self.weights(self.target)["artist mask"], .3)
        self.assertEqual(templates.snapshot(), before)

    def test_small_positive_weights_are_retained(self):
        self.source.vertex_groups.clear()
        self.source.vertex_groups.new(name="bone_0").add([0, 1, 2], 1. - 1e-5, "REPLACE")
        self.source.vertex_groups.new(name="bone_1").add([0, 1, 2], 1e-5, "REPLACE")
        transfer.transfer(bpy.context, [self.target], self.source)
        self.assertAlmostEqual(self.weights(self.target)["bone_1"], 1e-5, places=10)

    def test_four_influence_limit_reports_loss_and_can_reject(self):
        self.source.vertex_groups.clear()
        for index in range(6):
            group = self.source.vertex_groups.new(name="bone_%d" % index)
            group.add([index // 2], .5, "REPLACE")
        before = templates.snapshot()
        with self.assertRaisesRegex(ValueError, "discard"):
            transfer.transfer(bpy.context, [self.target], self.source, max_loss=0)
        self.assertEqual(templates.snapshot(), before)
        stats = transfer.transfer(bpy.context, [self.target], self.source, max_loss=1)
        self.assertEqual(stats["limited_vertices"], 3)
        self.assertGreater(stats["max_discarded_share"], 0)
        self.assertEqual(len(self.weights(self.target)), 4)
        self.assertAlmostEqual(sum(self.weights(self.target).values()), 1.)

    def test_invalid_reference_weights_and_pose_rejected(self):
        self.source.vertex_groups.clear()
        with self.assertRaisesRegex(ValueError, "positive weight"):
            transfer.transfer(bpy.context, [self.target], self.source)
        self.source.vertex_groups.new(name="bone_0").add([0, 1, 2], 1., "REPLACE")
        self.rig.pose.bones[0].matrix_basis = Matrix.Translation((1, 0, 0))
        with self.assertRaisesRegex(ValueError, "Reset"):
            transfer.transfer(bpy.context, [self.target], self.source)

    def test_existing_skin_and_bad_limits_are_not_overwritten(self):
        for distance, loss in ((0, .05), (float("nan"), .05), (.25, -1), (.25, float("nan"))):
            with self.subTest(distance=distance, loss=loss), self.assertRaises(ValueError):
                transfer.transfer(bpy.context, [self.target], self.source, distance, loss)
        self.target.vertex_groups.new(name="bone_0").add([0, 1, 2], .7, "REPLACE")
        original = self.weights(self.target)
        with self.assertRaisesRegex(ValueError, "existing bone"):
            transfer.transfer(bpy.context, [self.target], self.source)
        self.assertEqual(self.weights(self.target), original)

    def test_transferred_garment_can_prepare_clothing_shapes(self):
        self.target.data.uv_layers.new(name="UVMap")
        transfer.transfer(bpy.context, [self.target], self.source)
        clothing_create.prepare(bpy.context, self.target, "own_clothing")
        path = self.path.parent.parent / "clothes/models/own_clothing.glb"
        path.parent.mkdir(parents=True)
        self.assertEqual(bpy.ops.export_scene.gtasa_glb(filepath=str(path), validate=False), {"FINISHED"})
        result = subprocess.run([str(ROOT / "build/ResourceConverter.exe"), "validate", str(path)],
                                capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_skinny_triangle_interpolation_uses_stable_area_coordinates(self):
        corners = [Vector((0, 0, 0)), Vector((1, 0, 0)), Vector((1, .00001, 0))]
        point = corners[0] * .5 + corners[1] * .25 + corners[2] * .25
        values, loss, limited = transfer.interpolate(point, corners, (0, 1, 2),
                                                    [{"a": 1}, {"b": 1}, {"c": 1}], 0)
        self.assertEqual(dict(values), {"a": .5, "b": .25, "c": .25})
        self.assertEqual(loss, 0)
        self.assertFalse(limited)

    def test_delta_and_mirrored_transforms_preserve_world_geometry(self):
        self.target.delta_location = (.01, .01, 0)
        self.target.location = (.74, -.01, 0)
        self.target.scale.x = -1
        bpy.context.view_layer.update()
        before = [self.target.matrix_world @ vertex.co for vertex in self.target.data.vertices]
        transfer.transfer(bpy.context, [self.target], self.source)
        for vertex, value in zip(self.target.data.vertices, before):
            self.assertLess((self.target.matrix_world @ vertex.co - value).length, 1e-6)

    def test_delta_transform_fields_are_restored_after_failure(self):
        self.target.delta_location = (.01, .01, 0)
        self.target.location = (-.01, -.01, 0)
        before = {key: tuple(getattr(self.target, key)) for key in transfer.TRANSFORM_FIELDS}
        original = transfer.attach
        def fail(*args):
            original(*args)
            raise RuntimeError("forced transform rollback")
        with mock.patch.object(transfer, "attach", side_effect=fail):
            with self.assertRaises(RuntimeError):
                transfer.transfer(bpy.context, [self.target], self.source)
        self.assertEqual({key: tuple(getattr(self.target, key)) for key in transfer.TRANSFORM_FIELDS}, before)


if __name__ == "__main__":
    result = unittest.TextTestRunner(verbosity=2).run(
        unittest.defaultTestLoader.loadTestsFromTestCase(WeightTransferTests))
    if not result.wasSuccessful():
        raise RuntimeError("Blender weight transfer tests failed")
