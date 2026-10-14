"""Nullable wheel reference editing, picker checks and stale-data guards."""

import importlib
import sys
import tempfile
import unittest
from pathlib import Path

import bpy

sys.path.insert(0, str(Path(__file__).resolve().parent))
from blender_ped_parts import ADDON_MODULE

editor, data, templates, glb = [importlib.import_module(ADDON_MODULE + '.' + name)
    for name in ('vehicle_wheel', 'gtasa_data', 'templates', 'glb_file')]


class VehicleWheelTests(unittest.TestCase):
    def setUp(self):
        previous, category = bpy.context.scene, bpy.context.window_manager.gtasa_category
        before = templates.snapshot()
        self.addCleanup(templates.rollback, bpy.context, previous, category, before)
        bpy.context.window.scene = bpy.data.scenes.new('own wheel reference scene')
        self.root = bpy.data.objects.new('own_car', None)
        bpy.context.scene.collection.objects.link(self.root)
        bpy.context.view_layer.objects.active = self.root
        data.write(self.root, {'role': 'root', 'vehicleType': 'automobile',
            'wheels': {'model': None, 'scaleFront': .7, 'scaleRear': .8, 'upgradeClass': 1},
            'colors': [[1, 2]], 'handling': {'mass': 1000.}})
        bpy.context.window_manager.gtasa_category = 'vehicles'

    def test_reference_null_and_absent_preserve_siblings(self):
        original = data.read(self.root)
        editor.change(self.root, 'REFERENCE', 'vehicles/upgrades/wheel_own')
        self.assertEqual(data.get(self.root, editor.PATH), 'vehicles/upgrades/wheel_own')
        editor.change(self.root, 'DEFAULT')
        self.assertEqual(data.read(self.root), original)
        editor.change(self.root, 'UNSET')
        self.assertFalse(data.has(self.root, editor.PATH))
        self.assertEqual(data.get(self.root, ('wheels', 'scaleFront')), .7)
        self.assertEqual(data.get(self.root, ('colors',)), [[1, 2]])

    def test_invalid_paths_are_atomic(self):
        original = data.read(self.root)
        for path in ('objects/own', 'vehicles/upgrades/', 'vehicles/upgrades/wheel.glb',
                     'vehicles\\upgrades\\wheel', 'vehicles/upgrades/../wheel', 'vehicles/upgrades/x\0y'):
            with self.subTest(path=path), self.assertRaises(ValueError):
                editor.change(self.root, 'REFERENCE', path)
            self.assertEqual(data.read(self.root), original)

    def test_case_insensitive_logical_category_keeps_spelling(self):
        path = 'Vehicles/Upgrades/Wheel_Own'
        editor.change(self.root, 'REFERENCE', path)
        self.assertEqual(data.get(self.root, editor.PATH), path)

    def test_null_and_absent_have_distinct_stale_signatures(self):
        before = editor.signature(self.root)
        editor.change(self.root, 'UNSET')
        self.assertNotEqual(editor.signature(self.root), before)
        with self.assertRaisesRegex(RuntimeError, 'changed while editing'):
            bpy.ops.gtasa.vehicle_wheel(mode='DEFAULT', target=self.root.name, expected=before)
        self.assertFalse(data.has(self.root, editor.PATH))

    def test_foreign_root_and_invalid_wheels_are_rejected(self):
        foreign = bpy.data.objects.new('foreign vehicle', None)
        data.write(foreign, {'role': 'root', 'vehicleType': 'automobile'})
        with self.assertRaisesRegex(RuntimeError, 'no longer exists'):
            bpy.ops.gtasa.vehicle_wheel(mode='DEFAULT', target=foreign.name)
        data.put(self.root, ('wheels',), 'invalid')
        with self.assertRaisesRegex(ValueError, 'Repair the wheels object'):
            editor.change(self.root, 'DEFAULT')
        self.assertEqual(data.get(self.root, ('wheels',)), 'invalid')

    def test_picker_accepts_wheels_and_rejects_other_resources(self):
        with tempfile.TemporaryDirectory() as folder:
            wheel = Path(folder) / 'vehicles/upgrades/Wheel_Own.glb'
            wheel.parent.mkdir(parents=True)
            document = {'asset': {'version': '2.0'}, 'nodes': [{'extras': {'gtasa': {
                'role': 'root', 'slot': 'wheel'}}}]}
            glb.write(str(wheel), document, b'')
            self.assertEqual(editor.reference(str(wheel)), 'vehicles/upgrades/wheel_own')
            self.assertEqual(bpy.ops.gtasa.choose_vehicle_wheel(filepath=str(wheel), target=self.root.name), {'FINISHED'})
            previous = data.read(self.root)
            document['nodes'][0]['extras']['gtasa']['slot'] = 'spoiler'
            glb.write(str(wheel), document, b'')
            with self.assertRaisesRegex(RuntimeError, 'slot wheel'):
                bpy.ops.gtasa.choose_vehicle_wheel(filepath=str(wheel), target=self.root.name)
            self.assertEqual(data.read(self.root), previous)
            obj = Path(folder) / 'objects/own.glb'
            obj.parent.mkdir()
            glb.write(str(obj), document, b'')
            with self.assertRaisesRegex(ValueError, 'vehicles/upgrades'):
                editor.reference(str(obj))

    def test_picker_missing_source_preserves_reference(self):
        previous = data.read(self.root)
        with self.assertRaises(RuntimeError):
            bpy.ops.gtasa.choose_vehicle_wheel(filepath='Z:/own_missing/vehicles/upgrades/wheel.glb', target=self.root.name)
        self.assertEqual(data.read(self.root), previous)

    def test_bike_steer_angle_and_empty_wheels_survive(self):
        data.write(self.root, {'role': 'root', 'vehicleType': 'bike', 'wheels': {'bikeSteerAngle': 35.}})
        editor.change(self.root, 'DEFAULT')
        editor.change(self.root, 'UNSET')
        self.assertEqual(data.get(self.root, ('wheels',)), {'bikeSteerAngle': 35.})
        data.remove(self.root, ('wheels',))
        editor.change(self.root, 'DEFAULT')
        self.assertTrue(data.has(self.root, editor.PATH))
        self.assertIsNone(data.get(self.root, editor.PATH))


if __name__ == '__main__':
    result = unittest.TextTestRunner(verbosity=2).run(unittest.defaultTestLoader.loadTestsFromTestCase(VehicleWheelTests))
    if not result.wasSuccessful():
        raise RuntimeError('Vehicle wheel editor tests failed')
