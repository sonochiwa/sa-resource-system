"""Vehicle extras rule editing without order or root-data loss."""

import importlib
import json
import sys
import unittest
from pathlib import Path

import bpy

sys.path.insert(0, str(Path(__file__).resolve().parent))
from blender_ped_parts import ADDON_MODULE

editor, data, templates = [importlib.import_module(ADDON_MODULE + "." + name)
    for name in ("extra_rules", "gtasa_data", "templates")]


class ExtraRuleTests(unittest.TestCase):
    def setUp(self):
        previous = bpy.context.scene
        category = bpy.context.window_manager.gtasa_category
        before = templates.snapshot()
        self.addCleanup(templates.rollback, bpy.context, previous, category, before)
        bpy.context.window.scene = bpy.data.scenes.new("own extras scene")
        self.root = bpy.data.objects.new("own_car", None)
        bpy.context.scene.collection.objects.link(self.root)
        data.write(self.root, {"role": "root", "vehicleType": "car", "handling": {"mass": 1400.}})
        bpy.context.window_manager.gtasa_category = "vehicles"

    def test_add_edit_and_move_preserve_a_b_and_extra_order(self):
        a = {"rule": "always", "extras": [3, 1, 2]}
        b = {"rule": "onlyWhenRaining", "extras": [6]}
        editor.change(self.root, "ADD", entry=a)
        editor.change(self.root, "ADD", entry=b)
        self.assertEqual(data.get(self.root, ("extraRules",)), [a, b])
        editor.change(self.root, "UP", index=1)
        self.assertEqual(data.get(self.root, ("extraRules",)), [b, a])
        editor.change(self.root, "DOWN", index=0)
        editor.change(self.root, "EDIT", index=1, entry={"rule": "maybeHide"})
        self.assertEqual(data.get(self.root, ("extraRules",)), [a, {"rule": "maybeHide"}])
        self.assertEqual(data.get(self.root, ("handling", "mass")), 1400.)

    def test_remove_last_rule_keeps_valid_random_fallback(self):
        editor.change(self.root, "ADD", entry={"rule": "fullRandom"})
        editor.change(self.root, "REMOVE", index=0)
        self.assertEqual(data.get(self.root, ("extraRules",)), [])

    def test_invalid_rule_duplicate_and_extra_limits_are_atomic(self):
        original = data.read(self.root)
        for entry in ({"rule": "bad"}, {"rule": "always", "extras": [1, 1]},
                      {"rule": "always", "extras": [0]}, {"rule": "always", "extras": [7]},
                      {"rule": "always", "extras": [1, 2, 3, 4]}, {"rule": "always", "extras": [True]},
                      {"rule": "always", "extra": [1]}):
            with self.subTest(entry=entry), self.assertRaises(ValueError):
                editor.change(self.root, "ADD", entry=entry)
            self.assertEqual(data.read(self.root), original)

    def test_third_rule_and_invalid_indices_leave_data_unchanged(self):
        editor.change(self.root, "ADD", entry={"rule": "always"})
        editor.change(self.root, "ADD", entry={"rule": "fullRandom"})
        original = data.read(self.root)
        for action, index in (("ADD", -1), ("EDIT", 3), ("UP", 0), ("DOWN", 1)):
            with self.subTest(action=action), self.assertRaises(ValueError):
                editor.change(self.root, action, index=index, entry={"rule": "maybeHide"})
            self.assertEqual(data.read(self.root), original)

    def test_malformed_existing_rules_are_not_replaced(self):
        data.put(self.root, ("extraRules",), [{"rule": "unknown"}])
        original = data.read(self.root)
        with self.assertRaises(ValueError):
            editor.change(self.root, "EDIT", index=0, entry={"rule": "always"})
        self.assertEqual(data.read(self.root), original)

    def test_operator_keeps_full_random_stored_list_and_explicit_empty(self):
        self.assertEqual(bpy.ops.gtasa.extra_rule(action="ADD", rule="fullRandom", listed=True,
            count=3, first=3, second=1, third=2), {"FINISHED"})
        self.assertEqual(data.get(self.root, ("extraRules",))[0], {"rule": "fullRandom", "extras": [3, 1, 2]})
        self.assertEqual(bpy.ops.gtasa.extra_rule(action="EDIT", index=0, rule="always", listed=True, count=0), {"FINISHED"})
        self.assertEqual(data.get(self.root, ("extraRules",))[0], {"rule": "always", "extras": []})

    def test_stale_dialog_and_missing_target_do_not_mutate(self):
        expected = json.dumps([], sort_keys=True)
        editor.change(self.root, "ADD", entry={"rule": "always"})
        original = data.read(self.root)
        with self.assertRaisesRegex(RuntimeError, "changed while editing"):
            bpy.ops.gtasa.extra_rule(action="EDIT", index=0, rule="fullRandom", expected=expected)
        with self.assertRaisesRegex(RuntimeError, "no longer exists"):
            bpy.ops.gtasa.extra_rule(action="ADD", target="missing")
        self.assertEqual(data.read(self.root), original)


if __name__ == "__main__":
    result = unittest.TextTestRunner(verbosity=2).run(unittest.defaultTestLoader.loadTestsFromTestCase(ExtraRuleTests))
    if not result.wasSuccessful():
        raise RuntimeError("Blender vehicle extra rules tests failed")
