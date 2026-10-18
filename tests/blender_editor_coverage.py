"""Every complex schema field must reach an actual sidebar editor."""

import importlib
import sys
import unittest
from contextlib import ExitStack
from pathlib import Path
from types import SimpleNamespace
from unittest import mock

import bpy

sys.path.insert(0, str(Path(__file__).resolve().parent))
from blender_ped_parts import ADDON_MODULE

schema, panels, data = [importlib.import_module(ADDON_MODULE + "." + name)
                        for name in ("schema", "panels", "gtasa_data")]
EDITORS = ("vehicle_wheel", "mesh_indices", "uv_panels", "extra_rules",
           "texture_settings", "wheel_sets")


def complex_fields():
    fields = {}

    def visit(owner, node, path=()):
        node = schema.resolve(node)
        for key, child in schema.properties(node).items():
            child_path = path + (key,)
            kind = schema.kind(child)
            if kind == "unsupported":
                fields[(owner, child_path)] = child
            elif kind == "object":
                visit(owner, child, child_path)
        for branch in ("allOf", "oneOf", "anyOf"):
            for child in node.get(branch, ()):
                visit(owner, child, path)
        for branch in ("then", "else"):
            if branch in node:
                visit(owner, node[branch], path)

    for name in schema.ASSET_TYPES:
        visit("asset_" + name, schema.asset_definition(name))
    for owner, name in (("node", "nodeKeys"), ("mesh", "mesh"), ("material", "material")):
        visit(owner, schema.definition(name))
    return fields


class RecordingLayout:
    def __init__(self):
        self.labels = []
        self.fields = []

    def row(self, **_values):
        return self

    def column(self):
        return self

    def prop(self, _group, key, **_values):
        self.fields.append(key)

    def operator(self, *_args, **_values):
        return SimpleNamespace()

    def label(self, **values):
        self.labels.append(values.get("text", ""))


class EditorCoverageTests(unittest.TestCase):
    def setUp(self):
        self.block = bpy.data.objects.new("schema editor audit", None)
        self.addCleanup(bpy.data.objects.remove, self.block, do_unlink=True)

    def dispatch(self, owner, path, child, present):
        values = {}
        if present:
            parent = values
            for key in path[:-1]:
                parent[key] = {}
                parent = parent[key]
            parent[path[-1]] = schema.default_value(child)
        data.write(self.block, values)
        layout = RecordingLayout()
        group = SimpleNamespace(gtasa_schema={"type": "object", "properties": {path[-1]: child}})
        with ExitStack() as stack:
            handlers = [stack.enter_context(mock.patch.object(
                importlib.import_module(ADDON_MODULE + "." + module), "draw"))
                for module in EDITORS]
            panels.draw_group(layout, group, owner, self.block, path[:-1])
        return layout, handlers

    def test_all_complex_fields_have_editors_when_present_or_absent(self):
        fields = complex_fields()
        self.assertGreaterEqual(len(fields), 16, "Schema traversal lost existing complex fields")
        for (owner, path), child in fields.items():
            for present in (False, True):
                with self.subTest(owner=owner, path=path, present=present):
                    layout, handlers = self.dispatch(owner, path, child, present)
                    called = [handler for handler in handlers if handler.called]
                    self.assertEqual(len(called), 1, "No unique complex-field editor")
                    self.assertEqual(called[0].call_count, 1)
                    self.assertIn(self.block, called[0].call_args.args)
                    self.assertEqual(layout.labels, [], "Field fell back to a placeholder")

    def test_new_unhandled_collection_exposes_the_coverage_gap(self):
        child = {"type": "array", "items": {"type": "object", "properties": {
            "name": {"type": "string"}}}}
        self.assertEqual(schema.kind(child), "unsupported")
        layout, handlers = self.dispatch("mesh", ("futureRows",), child, True)
        self.assertFalse(any(handler.called for handler in handlers))
        self.assertTrue(any("custom property" in text for text in layout.labels))

    def test_collision_fields_follow_shape_without_changing_data(self):
        definition = schema.definition("collision")
        group = SimpleNamespace(gtasa_schema=definition)
        for shape, shown, hidden in (("box", "size", ("radius", "role", "faceOrder")),
                                     ("sphere", "radius", ("size", "role", "faceOrder")),
                                     ("mesh", "role", ("size", "radius"))):
            with self.subTest(shape=shape):
                values = {"shape": shape, "surface": "CAR", "piece": 7, "light": 19}
                data.write(self.block, {"collision": values})
                layout = RecordingLayout()
                panels.draw_group(layout, group, "object", self.block, ("collision",))
                self.assertIn(shown, layout.fields)
                self.assertTrue(all(key not in layout.fields for key in hidden))
                self.assertEqual(data.read(self.block), {"collision": values})

    def test_shape_edit_preserves_surface_piece_and_light(self):
        old_active = bpy.context.view_layer.objects.active
        self.addCleanup(setattr, bpy.context.view_layer.objects, "active", old_active)
        bpy.context.scene.collection.objects.link(self.block)
        bpy.context.view_layer.objects.active = self.block
        siblings = {"surface": "CAR", "piece": 7, "light": 19}
        data.write(self.block, {"collision": dict(shape="box", size=[1, 2, 3], **siblings)})
        group = bpy.context.window_manager.gtasa_object.collision
        group.shape = "sphere"
        group.radius = 1.25
        self.assertEqual(data.get(self.block, ("collision",)),
                         dict(shape="sphere", radius=1.25, **siblings))
        group.shape = "box"
        group.size = (2, 3, 4)
        self.assertEqual(data.get(self.block, ("collision",)),
                         dict(shape="box", size=[2, 3, 4], **siblings))

    def test_wheel_set_editor_follows_negated_slot_condition(self):
        definition = schema.asset_definition("upgrade")
        group = SimpleNamespace(gtasa_schema=definition)
        for slot, expected in (("wheel", True), ("spoiler", False)):
            with self.subTest(slot=slot):
                data.write(self.block, {"slot": slot})
                with ExitStack() as stack:
                    handlers = {name: stack.enter_context(mock.patch.object(
                        importlib.import_module(ADDON_MODULE + "." + name), "draw"))
                        for name in EDITORS}
                    panels.draw_group(RecordingLayout(), group, "asset_upgrade", self.block, ())
                self.assertEqual(handlers["wheel_sets"].called, expected)
        values = {"slot": "wheel", "wheelSets": [{"set": 1}], "drawDistance": 100.}
        schema.apply_rules(definition, values, "slot")
        self.assertEqual(values["wheelSets"], [{"set": 1}])
        values["slot"] = "spoiler"
        schema.apply_rules(definition, values, "slot")
        self.assertNotIn("wheelSets", values)


if __name__ == "__main__":
    unittest.main(argv=[sys.argv[0]])
