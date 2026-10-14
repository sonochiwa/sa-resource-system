"""Own-resource placement and IPL serialization checks."""

import importlib
import math
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

import bpy
from mathutils import Quaternion

sys.path.insert(0, str(Path(__file__).resolve().parent))
from blender_ped_parts import ADDON_MODULE

placement, templates, glb, data, io_ops = [importlib.import_module(ADDON_MODULE + '.' + name)
    for name in ('placements', 'templates', 'glb_file', 'gtasa_data', 'io_ops')]


class PlacementTests(unittest.TestCase):
    def setUp(self):
        previous, category = bpy.context.scene, bpy.context.window_manager.gtasa_category
        before = {kind: {item.name for item in getattr(bpy.data, kind)}
                  for kind in ('objects', 'scenes', 'meshes', 'materials')}
        previous_name = previous.name
        def cleanup():
            bpy.context.window.scene = bpy.data.scenes[previous_name]
            bpy.context.window_manager.gtasa_category = category
            for kind, names in before.items():
                collection = getattr(bpy.data, kind)
                for item in list(collection):
                    if item.name not in names:
                        collection.remove(item, do_unlink=True)
        self.addCleanup(cleanup)
        bpy.context.window.scene = bpy.data.scenes.new('placement test source')
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.path = Path(self.temp.name) / 'objects/own_box.glb'
        self.path.parent.mkdir()
        glb.write(str(self.path), {'asset': {'version': '2.0'}, 'nodes': [
            {'extras': {'gtasa': {'role': 'root', 'drawDistance': 100., 'legacyId': 19000}}}]}, b'')

    def marker(self):
        return placement.add(bpy.context, str(self.path))

    def fields(self):
        return [line.split(', ') for line in placement.text(bpy.context.scene).splitlines()[1:-1]]

    def test_separate_scene_preserves_source_and_cursor(self):
        templates.create(bpy.context, 'own_resource')
        previous = bpy.context.scene
        root = data.root_object()
        original = data.read(root)
        previous.cursor.location = (2498., -1672., 14.1)
        marker = self.marker()
        self.assertNotEqual(bpy.context.scene, previous)
        self.assertEqual(bpy.context.window_manager.gtasa_category, 'NONE')
        self.assertEqual(data.read(root), original)
        self.assertIn(root.name, previous.objects)
        self.assertAlmostEqual(marker.location.z, 14.1, places=5)
        self.assertEqual(len(bpy.context.scene.objects), 1)

    def test_z_heading_and_full_quaternion_use_game_convention(self):
        marker = self.marker()
        marker.location = (12., -34., 56.)
        marker.rotation_euler.z = math.pi / 2
        bpy.context.view_layer.update()
        fields = self.fields()[0]
        self.assertEqual(fields[:3], ['19000', 'own_box', '0'])
        x, y, z, w = map(float, fields[6:10])
        heading = math.acos(w) * (2 if z < 0 else -2)
        self.assertAlmostEqual(heading, math.pi / 2, places=6)
        marker.rotation_euler = (.4, -.7, .9)
        bpy.context.view_layer.update()
        values = list(map(float, self.fields()[0][6:10]))
        loaded = Quaternion((values[3], -values[0], -values[1], -values[2])).to_matrix()
        expected = marker.matrix_world.to_3x3()
        self.assertLess(max(abs(loaded[r][c] - expected[r][c]) for r in range(3) for c in range(3)), 1e-6)

    def test_deterministic_lod_indices_and_cycle_guard(self):
        first, second = self.marker(), self.marker()
        first.name, second.name = 'z_detail', 'a_lod'
        first.rs_placement.lod = second
        rows = self.fields()
        self.assertEqual([row[-1] for row in rows], ['-1', '0'])
        second.rs_placement.lod = first
        with self.assertRaisesRegex(ValueError, 'cycle'):
            placement.text(bpy.context.scene)
        second.rs_placement.lod = None
        first.rs_placement.lod = first
        with self.assertRaisesRegex(ValueError, 'another placement'):
            placement.text(bpy.context.scene)

    def test_invalid_identity_creates_nothing(self):
        original_scene = bpy.context.scene
        count = len(bpy.data.objects)
        document, binary = glb.read(str(self.path))
        del document['nodes'][0]['extras']['gtasa']['legacyId']
        glb.write(str(self.path), document, binary)
        with self.assertRaisesRegex(ValueError, 'legacyId'):
            self.marker()
        self.assertEqual(bpy.context.scene, original_scene)
        self.assertEqual(len(bpy.data.objects), count)

    def test_identity_changes_preserve_destination(self):
        self.marker()
        destination = Path(self.temp.name) / 'map.ipl'
        destination.write_bytes(b'original destination')
        document, binary = glb.read(str(self.path))
        document['nodes'][0]['extras']['gtasa']['legacyId'] = 19001
        glb.write(str(self.path), document, binary)
        with self.assertRaisesRegex(ValueError, 'identity changed'):
            placement.write(bpy.context.scene, destination)
        self.assertEqual(destination.read_bytes(), b'original destination')

    def test_scale_reflection_shear_and_small_tilt_rejected(self):
        marker = self.marker()
        for scale in ((2, 1, 1), (-1, 1, 1)):
            marker.scale = scale
            bpy.context.view_layer.update()
            with self.assertRaisesRegex(ValueError, 'position and rotation only'):
                placement.text(bpy.context.scene)
        marker.scale = (1, 1, 1)
        marker.rotation_euler.x = .02
        bpy.context.view_layer.update()
        with self.assertRaisesRegex(ValueError, 'small IPL tilt'):
            placement.text(bpy.context.scene)
        marker.rotation_euler.x = 0
        bpy.context.view_layer.update()
        parent = bpy.data.objects.new('sheared parent', None)
        bpy.context.scene.collection.objects.link(parent)
        parent.scale = (2, 1, 1)
        marker.parent = parent
        marker.rotation_euler.z = .6
        bpy.context.view_layer.update()
        with self.assertRaisesRegex(ValueError, 'position and rotation only'):
            placement.text(bpy.context.scene)

    def test_atomic_write_and_replace_failure_cleanup(self):
        self.marker()
        destination = Path(self.temp.name) / 'map.ipl'
        placement.write(bpy.context.scene, destination)
        payload = destination.read_bytes()
        self.assertTrue(payload.startswith(b'inst\n19000, own_box, 0,'))
        self.assertTrue(payload.endswith(b'-1\nend\n'))
        with mock.patch.object(placement.os, 'replace', side_effect=OSError('own failure')):
            with self.assertRaises(OSError):
                placement.write(bpy.context.scene, destination)
        self.assertEqual(destination.read_bytes(), payload)
        self.assertFalse(list(destination.parent.glob('.rs_placement_*.tmp')))

    def test_placement_scene_cannot_overwrite_a_model_glb(self):
        self.marker()
        destination = Path(self.temp.name) / 'objects/destination.glb'
        destination.write_bytes(b'keep this model')
        with self.assertRaisesRegex(ValueError, 'placement scene as IPL'):
            io_ops.write_export(bpy.context, str(destination), 'objects', {})
        self.assertEqual(destination.read_bytes(), b'keep this model')

    def test_external_lod_and_constraints_rejected(self):
        marker = self.marker()
        other = bpy.data.objects.new('outside placement scene', None)
        other.rs_placement.enabled = True
        marker.rs_placement.lod = other
        with self.assertRaisesRegex(ValueError, 'another placement'):
            placement.text(bpy.context.scene)
        marker.rs_placement.lod = None
        marker.constraints.new('COPY_LOCATION')
        with self.assertRaisesRegex(ValueError, 'constraints'):
            placement.text(bpy.context.scene)

    def test_save_reopen_retains_markers_and_lod_links(self):
        first, second = self.marker(), self.marker()
        first.rs_placement.interior = 7
        first.rs_placement.lod = second
        expected = placement.text(bpy.context.scene)
        path = str(Path(self.temp.name) / 'saved.blend')
        bpy.ops.wm.save_as_mainfile(filepath=path)
        bpy.ops.wm.open_mainfile(filepath=path)
        self.assertEqual(placement.text(bpy.context.scene), expected)


if __name__ == '__main__':
    unittest.main(argv=[sys.argv[0]])
