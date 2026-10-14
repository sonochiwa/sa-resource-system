"""Typed upgrade wheel membership editing and native validation."""

import importlib
import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

import bpy

sys.path.insert(0, str(Path(__file__).resolve().parent))
from blender_ped_parts import ADDON_MODULE, ROOT

wheel, data, templates, glb = [importlib.import_module(ADDON_MODULE + "." + name)
    for name in ("wheel_sets", "gtasa_data", "templates", "glb_file")]


class WheelSetTests(unittest.TestCase):
    def setUp(self):
        previous = bpy.context.scene
        category = bpy.context.window_manager.gtasa_category
        before = templates.snapshot()
        self.addCleanup(templates.rollback, bpy.context, previous, category, before)
        bpy.context.window.scene = bpy.data.scenes.new("own wheel editing")
        self.root = bpy.data.objects.new("own_wheel", None)
        bpy.context.scene.collection.objects.link(self.root)
        data.write(self.root, {"role": "root", "slot": "wheel", "drawDistance": 100.,
                              "wheelSets": [{"set": 0}], "shop": {"price": 1234}})
        bpy.context.window_manager.gtasa_category = "vehicles/upgrades"

    def test_add_edit_and_optional_position_preserve_other_fields(self):
        wheel.change(self.root, "ADD", number=2, position=14)
        wheel.change(self.root, "EDIT", index=0, number=3, position=0)
        self.assertEqual(data.get(self.root, ("wheelSets",)), [{"set": 3, "position": 0}, {"set": 2, "position": 14}])
        wheel.change(self.root, "EDIT", index=0, number=3)
        self.assertEqual(data.get(self.root, ("wheelSets",))[0], {"set": 3})
        self.assertEqual(data.get(self.root, ("shop", "price")), 1234)

    def test_move_and_remove_preserve_entry_order_and_values(self):
        wheel.change(self.root, "ADD", number=1, position=3)
        wheel.change(self.root, "UP", index=1)
        self.assertEqual(data.get(self.root, ("wheelSets",))[0], {"set": 1, "position": 3})
        wheel.change(self.root, "DOWN", index=0)
        wheel.change(self.root, "REMOVE", index=0)
        self.assertEqual(data.get(self.root, ("wheelSets",)), [{"set": 1, "position": 3}])

    def test_duplicate_invalid_and_last_removal_are_atomic(self):
        original = data.read(self.root)
        for action, kwargs in (("ADD", {"number": 0}), ("ADD", {"number": 4}),
                               ("EDIT", {"index": 8}), ("UP", {"index": 0}),
                               ("REMOVE", {"index": 0}), ("ADD", {"number": 1, "position": 15})):
            with self.subTest(action=action, kwargs=kwargs), self.assertRaises(ValueError):
                wheel.change(self.root, action, **kwargs)
            self.assertEqual(data.read(self.root), original)

    def test_four_sets_and_replacement_duplicate(self):
        for number in range(1, 4):
            wheel.change(self.root, "ADD", number=number)
        original = data.read(self.root)
        with self.assertRaises(ValueError):
            wheel.change(self.root, "EDIT", index=2, number=1)
        self.assertEqual(data.read(self.root), original)

    def test_wrong_slot_and_malformed_entries_are_not_overwritten(self):
        for values in ({"role": "root", "slot": "spoiler"},
                       {"role": "root", "slot": "wheel", "wheelSets": [{"set": 9}]},
                       {"role": "root", "slot": "wheel", "wheelSets": "invalid"}):
            data.write(self.root, values)
            with self.assertRaises(ValueError):
                wheel.change(self.root, "ADD", number=1)
            self.assertEqual(data.read(self.root), values)

    def test_direct_operator_and_missing_target(self):
        self.assertEqual(bpy.ops.gtasa.wheel_set(action="ADD", number=1, ordered=True, position=7), {"FINISHED"})
        self.assertEqual(data.get(self.root, ("wheelSets",))[-1], {"set": 1, "position": 7})
        with self.assertRaisesRegex(RuntimeError, "no longer exists"):
            bpy.ops.gtasa.wheel_set(action="EDIT", index=0, target="missing")

    def test_stale_dialog_does_not_overwrite_changed_memberships(self):
        expected = json.dumps(data.get(self.root, ("wheelSets",)), sort_keys=True)
        wheel.change(self.root, "ADD", number=1)
        original = data.read(self.root)
        with self.assertRaisesRegex(RuntimeError, "changed while editing"):
            bpy.ops.gtasa.wheel_set(action="EDIT", index=0, number=2, expected=expected)
        self.assertEqual(data.read(self.root), original)

    def test_exported_membership_uses_native_validator(self):
        mesh = bpy.data.meshes.new("own_wheel")
        mesh.from_pydata([(0, 0, 0), (.2, 0, 0), (0, .2, 0)], [], [(0, 1, 2)])
        obj = bpy.data.objects.new("wheel mesh", mesh)
        bpy.context.scene.collection.objects.link(obj)
        obj.parent = self.root
        wheel.change(self.root, "ADD", number=3, position=14)
        with tempfile.TemporaryDirectory(prefix="rs_wheel_sets_") as folder:
            path = Path(folder) / "vehicles/upgrades/own_wheel.glb"
            path.parent.mkdir(parents=True)
            self.assertEqual(bpy.ops.export_scene.gtasa_glb(filepath=str(path), validate=False), {"FINISHED"})
            document, _ = glb.read(str(path))
            root = next(node for node in document["nodes"] if node.get("extras", {}).get("gtasa", {}).get("role") == "root")
            self.assertEqual(root["extras"]["gtasa"]["wheelSets"], [{"set": 0}, {"set": 3, "position": 14}])
            done = subprocess.run([str(ROOT / "build/ResourceConverter.exe"), "validate", str(path)], capture_output=True, text=True)
            self.assertEqual(done.returncode, 0, done.stdout + done.stderr)


if __name__ == "__main__":
    result = unittest.TextTestRunner(verbosity=2).run(unittest.defaultTestLoader.loadTestsFromTestCase(WheelSetTests))
    if not result.wasSuccessful():
        raise RuntimeError("Blender wheel-set tests failed")
