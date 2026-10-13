"""Vehicle authoring uses the native converter's class tables, without game files."""

import importlib
import json
import subprocess
import sys
import unittest
from pathlib import Path
from unittest import mock

import bpy
from mathutils import Matrix

sys.path.insert(0, str(Path(__file__).resolve().parent))
from blender_ped_parts import ADDON_MODULE, ROOT

authoring, data, templates, io_ops = [importlib.import_module(ADDON_MODULE + "." + module)
    for module in ("vehicle_authoring", "gtasa_data", "templates", "io_ops")]


class VehicleAuthoringTests(unittest.TestCase):
    def setUp(self):
        self.previous = bpy.context.scene
        self.category = bpy.context.window_manager.gtasa_category
        self.before = templates.snapshot()
        self.addCleanup(templates.rollback, bpy.context, self.previous, self.category, self.before)
        self.scene = bpy.data.scenes.new("vehicle authoring")
        bpy.context.window.scene = self.scene
        self.root = bpy.data.objects.new("own vehicle", None)
        self.scene.collection.objects.link(self.root)
        data.write(self.root, {"role": "root", "vehicleType": "automobile"})
        self.root.select_set(True)
        bpy.context.view_layer.objects.active = self.root
        bpy.context.window_manager.gtasa_category = "vehicles"
        prefs = io_ops.preferences(bpy.context)
        previous = prefs.converter_path
        self.addCleanup(setattr, prefs, "converter_path", previous)
        prefs.converter_path = str(ROOT / "build/ResourceConverter.exe")

    def table(self, vehicle_type="automobile"):
        data.put(self.root, ("vehicleType",), vehicle_type)
        return authoring.description(bpy.context)

    def test_native_description_covers_every_class_and_schema_role(self):
        expected = {"automobile": 24, "monsterTruck": 22, "quad": 19, "heli": 21,
                    "plane": 24, "boat": 12, "train": 17, "rcHeli": 7,
                    "rcPlane": 3, "bike": 9, "bmx": 9, "trailer": 22}
        for vehicle_type, count in expected.items():
            with self.subTest(vehicle_type=vehicle_type):
                table = self.table(vehicle_type)
                self.assertEqual(table["formatVersion"], 1)
                parts = [entry for entry in table["entries"] if entry["kind"] == "part"]
                self.assertEqual(len(parts), count)
                self.assertEqual(len({entry["key"] for entry in table["entries"]}), len(table["entries"]))
                mounts = [entry for entry in table["entries"] if entry["kind"] == "mount"]
                self.assertEqual(len(mounts), 16 if vehicle_type == "automobile" else 0)
                self.assertEqual(table["hasExtras"], vehicle_type not in ("train", "rcHeli", "rcPlane"))

    def test_component_is_at_cursor_under_transformed_parent(self):
        table = self.table()
        self.root.matrix_world = Matrix.Translation((10, 20, 30))
        self.scene.cursor.location = (12, 23, 34)
        bpy.context.view_layer.update()
        node = authoring.add_component(bpy.context, "wheel_rf_dummy", table, self.root.name)
        self.assertEqual(data.read(node), {"role": "wheel", "side": "rf"})
        self.assertEqual(node.parent, self.root)
        self.assertEqual(tuple(node.matrix_world.translation), (12, 23, 34))
        self.assertEqual(bpy.context.object, node)
        self.assertEqual(bpy.context.selected_objects, [node])

    def test_duplicate_part_variants_and_mount_alias_are_rejected(self):
        table = self.table()
        node = authoring.add_component(bpy.context, "door_lf_dummy", table)
        data.put(node, ("state",), "damaged")
        with self.assertRaisesRegex(ValueError, "already exists"):
            authoring.add_component(bpy.context, "door_lf_dummy", table)
        mount = authoring.add_component(bpy.context, "ug_spoiler", table)
        data.put(mount, ("state",), "ok")
        with self.assertRaisesRegex(ValueError, "already exists"):
            authoring.add_component(bpy.context, "ug_spoiler", table)
        damaged = authoring.add_component(bpy.context, "ug_spoiler_dam", table)
        self.assertEqual(data.get(damaged, ("state",)), "damaged")

    def test_class_change_and_wrong_role_are_rejected_before_mutation(self):
        table = self.table("automobile")
        before = templates.snapshot()
        data.put(self.root, ("vehicleType",), "boat")
        with self.assertRaisesRegex(ValueError, "type changed"):
            authoring.add_component(bpy.context, "door_lf_dummy", table)
        table = self.table("boat")
        with self.assertRaisesRegex(ValueError, "Choose one"):
            authoring.add_component(bpy.context, "door_lf_dummy", table)
        self.assertEqual(templates.snapshot(), before)

    def test_extras_use_class_attachment_and_dummies_use_root(self):
        table = self.table()
        chassis = authoring.add_component(bpy.context, "chassis", table)
        extra = authoring.add_component(bpy.context, "extra1", table, self.root.name)
        self.assertEqual(extra.parent, chassis)
        dummy = authoring.add_component(bpy.context, "headlights", table, chassis.name)
        self.assertEqual(dummy.parent, self.root)
        table = self.table("boat")
        extra = authoring.add_component(bpy.context, "extra2", table, chassis.name)
        self.assertEqual(extra.parent, self.root)

    def test_failure_removes_created_node_and_restores_selection(self):
        table = self.table()
        before = templates.snapshot()
        with mock.patch.object(data, "write", side_effect=RuntimeError("forced data write failure")):
            with self.assertRaisesRegex(RuntimeError, "forced"):
                authoring.add_component(bpy.context, "wheel_rf_dummy", table)
        self.assertEqual(templates.snapshot(), before)
        self.assertEqual(bpy.context.object, self.root)
        self.assertEqual(bpy.context.selected_objects, [self.root])

    def test_missing_or_old_converter_is_reported(self):
        prefs = io_ops.preferences(bpy.context)
        prefs.converter_path = str(ROOT / "build/nonexistent-converter.exe")
        with self.assertRaisesRegex(ValueError, "Set the"):
            self.table()
        prefs.converter_path = str(ROOT / "build/ResourceConverter.exe")
        result = subprocess.CompletedProcess([], 2, "", "Unknown command")
        with mock.patch.object(authoring.subprocess, "run", return_value=result):
            with self.assertRaisesRegex(ValueError, "matching converter"):
                self.table()

    def test_native_command_unknown_type_and_missing_argument(self):
        for arguments in (["not_a_type"], []):
            result = subprocess.run([str(ROOT / "build/ResourceConverter.exe"), "describe-vehicle", *arguments],
                                    capture_output=True, text=True)
            self.assertEqual(result.returncode, 2)
            self.assertFalse(result.stdout.strip())

    def test_operator_uses_live_native_description(self):
        table = self.table()
        self.assertEqual(bpy.ops.gtasa.add_vehicle_component(
            table_json=json.dumps(table), entry="wheel_rf_dummy", parent=self.root.name), {"FINISHED"})
        self.assertEqual(data.get(bpy.context.object, ("side",)), "rf")


if __name__ == "__main__":
    result = unittest.TextTestRunner(verbosity=2).run(
        unittest.defaultTestLoader.loadTestsFromTestCase(VehicleAuthoringTests))
    if not result.wasSuccessful():
        raise RuntimeError("Blender vehicle authoring tests failed")
