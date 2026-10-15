"""Check imported linear colour precision and primitive ordering in Blender."""

import importlib
from pathlib import Path
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest import mock

import bpy
import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
from blender_ped_parts import ADDON_MODULE, glb_file

colours = importlib.import_module(ADDON_MODULE + '.import_colours')


class ColourTests(unittest.TestCase):
    def fixture(self, mode=4, rgb=False, normalized=False, missing=False):
        self.rgba = np.asarray([[.00123, .01234, .12345, .23456],
                                [.34567, .45678, .56789, .67891],
                                [.78912, .89123, .91234, .92345]], dtype='<f4')
        positions = np.asarray([[0, 0, 0], [1, 0, 0], [0, 1, 0]], dtype='<f4')
        if mode == 5:
            positions = np.concatenate((positions, [[1, 1, 0]])).astype('<f4')
            self.rgba = np.concatenate((self.rgba, [[.013, .023, .033, .043]])).astype('<f4')
        count = len(positions)
        data = self.rgba[:, :3] if rgb else self.rgba
        if normalized:
            data = (data * 65535).astype('<u2')
            self.rgba[:, :data.shape[1]] = data.astype(np.float32) / 65535
        if rgb:
            self.rgba[:, 3] = 1
        binary = positions.tobytes() + data.tobytes()
        primitive = {'attributes': {'POSITION': 0, 'COLOR_0': 1}, 'mode': mode}
        primitives = [primitive]
        if missing:
            primitives.append({'attributes': {'POSITION': 0}, 'mode': mode})
        document = {'asset': {'version': '2.0'}, 'scene': 0,
                    'scenes': [{'nodes': [0]}], 'nodes': [{'mesh': 0}],
                    'meshes': [{'primitives': primitives}],
                    'buffers': [{'byteLength': len(binary)}],
                    'bufferViews': [{'buffer': 0, 'byteLength': positions.nbytes},
                                    {'buffer': 0, 'byteOffset': positions.nbytes,
                                     'byteLength': data.nbytes}],
                    'accessors': [{'bufferView': 0, 'componentType': 5126,
                                   'count': count, 'type': 'VEC3',
                                   'min': [0, 0, 0], 'max': [1, 1, 0]},
                                  {'bufferView': 1, 'componentType': 5123 if normalized else 5126,
                                   'normalized': normalized, 'count': count,
                                   'type': 'VEC3' if rgb else 'VEC4'}]}
        return document, binary

    def imported(self, **options):
        document, binary = self.fixture(**options)
        bpy.context.window.scene = bpy.data.scenes.new('colour precision')
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / 'own.glb'
            glb_file.write(path, document, binary)
            with colours.captured():
                result = bpy.ops.import_scene.gltf(filepath=str(path), merge_vertices=False)
            self.assertEqual(result, {'FINISHED'})
        mesh = next(obj.data for obj in bpy.context.scene.objects if obj.type == 'MESH')
        layer = mesh.color_attributes['Color']
        self.assertEqual(layer.data_type, 'FLOAT_COLOR')
        self.assertEqual(mesh.color_attributes.active_color.name, 'Color')
        self.assertEqual(mesh.color_attributes[mesh.color_attributes.render_color_index].name, 'Color')
        actual = np.asarray([list(item.color) for item in layer.data], dtype=np.float32)
        return layer, actual

    def test_float_rgba_has_no_byte_quantization(self):
        layer, actual = self.imported()
        self.assertEqual(layer.domain, 'CORNER')
        np.testing.assert_array_equal(actual, self.rgba)

    def test_rgb_gains_opaque_alpha(self):
        _, actual = self.imported(rgb=True)
        np.testing.assert_array_equal(actual, self.rgba)

    def test_normalized_sixteen_bit_values_keep_precision(self):
        _, actual = self.imported(normalized=True)
        np.testing.assert_array_equal(actual, self.rgba)

    def test_uncoloured_material_primitive_is_white(self):
        _, actual = self.imported(missing=True)
        np.testing.assert_array_equal(actual, np.concatenate((self.rgba, np.ones((3, 4)))))

    def test_points_keep_point_domain(self):
        layer, actual = self.imported(mode=0)
        self.assertEqual(layer.domain, 'POINT')
        np.testing.assert_array_equal(actual, self.rgba)

    def test_triangle_strip_uses_expanded_corner_order(self):
        _, actual = self.imported(mode=5)
        np.testing.assert_array_equal(actual, self.rgba[[0, 1, 2, 1, 3, 2]])

    def test_import_hook_is_restored_after_failure(self):
        from io_scene_gltf2.blender.imp import mesh as importer
        gltf = SimpleNamespace(data=SimpleNamespace(meshes=[object()]),
                               decode_accessor_cache={'own cached value': 1})
        with mock.patch.object(importer, 'create_mesh', return_value=object()) as original:
            with mock.patch.object(colours, 'restore', side_effect=RuntimeError('own failure')):
                with self.assertRaisesRegex(RuntimeError, 'own failure'):
                    with colours.captured():
                        importer.create_mesh(gltf, 0, None)
            self.assertIs(importer.create_mesh, original)
        self.assertEqual(gltf.decode_accessor_cache, {})


if __name__ == '__main__':
    unittest.main(argv=[sys.argv[0]])
