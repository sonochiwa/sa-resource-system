"""Corner-normal, winding and UV fidelity during ped/clothing preparation."""

import importlib
import sys
import unittest
from pathlib import Path

import bpy
from mathutils import Matrix, Vector

sys.path.insert(0, str(Path(__file__).resolve().parent))
from blender_ped_parts import ADDON_MODULE

accessory, clothing, templates = [importlib.import_module(ADDON_MODULE + '.' + name)
    for name in ('ped_accessory', 'clothing_create', 'templates')]


class GeometryPreparationTests(unittest.TestCase):
    def setUp(self):
        previous, category = bpy.context.scene, bpy.context.window_manager.gtasa_category
        before = templates.snapshot()
        self.addCleanup(templates.rollback, bpy.context, previous, category, before)
        bpy.context.window.scene = bpy.data.scenes.new('own geometry preparation')
        self.scene = bpy.context.scene
        mesh = bpy.data.meshes.new('own corner geometry')
        mesh.from_pydata([(0, 0, 0), (1, 0, 0), (0, 1, 0), (1, 1, 0)], [], [(0, 1, 2), (1, 3, 2)])
        self.obj = bpy.data.objects.new('own source', mesh)
        self.scene.collection.objects.link(self.obj)
        uv = mesh.uv_layers.new(name='UVMap')
        marker = mesh.attributes.new('own_corner', 'INT', 'CORNER')
        for index in range(len(mesh.loops)):
            marker.data[index].value = index
            uv.data[index].uv = (index / 10., index / 20.)
        mesh.normals_split_custom_set([Vector((.1 + .1 * index, .2, 1)).normalized()
                                       for index in range(len(mesh.loops))])
        self.normals = [item.vector.copy() for item in mesh.corner_normals]
        self.vertices = [vertex.co.copy() for vertex in mesh.vertices]
        self.uvs = [item.uv.copy() for item in uv.data]
        rig = bpy.data.armatures.new('own rig')
        self.rig = bpy.data.objects.new('own rig', rig)
        self.scene.collection.objects.link(self.rig)

    def check(self, mesh, matrix):
        normal_matrix = matrix.inverted().transposed().to_3x3()
        marker = mesh.attributes['own_corner']
        for index, item in enumerate(marker.data):
            expected = (normal_matrix @ self.normals[item.value]).normalized()
            # Blender stores custom normals in a packed representation.
            self.assertLess((mesh.corner_normals[index].vector - expected).length, 2e-4)
            self.assertEqual(tuple(mesh.uv_layers[0].data[index].uv), tuple(self.uvs[item.value]))
        for index, vertex in enumerate(mesh.vertices):
            self.assertLess((vertex.co - matrix @ self.vertices[index]).length, 1e-6)
        self.assertNotIn('_rs_bake_corner', mesh.attributes)
        self.assertEqual([tuple(vertex.co) for vertex in self.obj.data.vertices],
                         [tuple(vertex) for vertex in self.vertices])
        self.assertEqual([tuple(item.vector) for item in self.obj.data.corner_normals],
                         [tuple(normal) for normal in self.normals])
        self.assertGreater(mesh.polygons[0].normal.z, 0.)

    def test_accessory_nonuniform_custom_normals(self):
        matrix = Matrix.Diagonal((2., 3., .5, 1.))
        mesh = accessory._prepare([(self.obj, matrix)], self.obj)[0][1]
        self.check(mesh, matrix)

    def test_accessory_mirror_custom_normals_and_uvs(self):
        matrix = Matrix.Diagonal((-2., 3., .5, 1.))
        mesh = accessory._prepare([(self.obj, matrix)], self.obj)[0][1]
        self.check(mesh, matrix)

    def test_clothing_nonuniform_custom_normals(self):
        matrix = Matrix.Diagonal((2., 3., .5, 1.))
        obj = clothing.make_shape(self.scene, self.obj, self.rig, matrix, 'normal')
        self.check(obj.data, matrix)

    def test_clothing_mirror_custom_normals_and_uvs(self):
        matrix = Matrix.Diagonal((-2., 3., .5, 1.))
        obj = clothing.make_shape(self.scene, self.obj, self.rig, matrix, 'normal')
        self.check(obj.data, matrix)

    def test_accessory_singular_batch_rolls_back_copies(self):
        count = len(bpy.data.meshes)
        with self.assertRaisesRegex(ValueError, 'invertible'):
            accessory._prepare([(self.obj, Matrix.Identity(4)),
                                (self.obj, Matrix.Diagonal((0., 1., 1., 1.)))], self.obj)
        self.assertEqual(len(bpy.data.meshes), count)

    def test_clothing_quad_triangulation_keeps_mirrored_corner_data(self):
        mesh = bpy.data.meshes.new('own quad')
        mesh.from_pydata(self.vertices, [], [(0, 1, 3, 2)])
        self.obj.data = mesh
        uv = mesh.uv_layers.new(name='UVMap')
        marker = mesh.attributes.new('own_corner', 'INT', 'CORNER')
        for index in range(4):
            marker.data[index].value = index
            uv.data[index].uv = self.uvs[index]
        mesh.normals_split_custom_set(self.normals[:4])
        self.normals = [item.vector.copy() for item in mesh.corner_normals]
        matrix = Matrix.Diagonal((-2., 3., .5, 1.))
        obj = clothing.make_shape(self.scene, self.obj, self.rig, matrix, 'normal')
        self.assertTrue(all(len(face.vertices) == 3 for face in obj.data.polygons))
        self.check(obj.data, matrix)


if __name__ == '__main__':
    result = unittest.TextTestRunner(verbosity=2).run(unittest.defaultTestLoader.loadTestsFromTestCase(GeometryPreparationTests))
    if not result.wasSuccessful():
        raise RuntimeError('Geometry preparation tests failed')
