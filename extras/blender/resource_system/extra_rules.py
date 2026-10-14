"""Typed vehicle extra-selection rules, preserving A/B and extra order."""

import json

import bpy

from . import gtasa_data, schema, upgrade_setup


def change(root, action, index=-1, entry=None):
    if gtasa_data.get(root, ("role",)) != "root" or not gtasa_data.has(root, ("vehicleType",)):
        raise ValueError("Choose a vehicle resource root")
    rule = schema.asset_definition("vehicle")["properties"]["extraRules"]
    entries = gtasa_data.get(root, ("extraRules",), [])
    upgrade_setup.check(entries, rule, "extraRules")
    entries = [dict(value) for value in entries]
    if action in ("ADD", "EDIT"):
        upgrade_setup.check(entry, rule["items"], "extraRules entry")
    if action == "ADD":
        entries.append(entry)
    else:
        if not 0 <= index < len(entries):
            raise ValueError("The extra rule no longer exists")
        if action == "EDIT":
            entries[index] = entry
        elif action == "REMOVE":
            entries.pop(index)
        elif action in ("UP", "DOWN"):
            other = index + (-1 if action == "UP" else 1)
            if not 0 <= other < len(entries):
                raise ValueError("The rule is already at the end of the list")
            entries[index], entries[other] = entries[other], entries[index]
        else:
            raise ValueError("Unknown extra-rule action")
    upgrade_setup.check(entries, rule, "extraRules")
    gtasa_data.put(root, ("extraRules",), entries)


class GTASA_OT_extra_rule(bpy.types.Operator):
    """Edit the vehicle's A/B extra-selection rules"""
    bl_idname = "gtasa.extra_rule"
    bl_label = "Vehicle Extra Rule"
    bl_options = {"REGISTER", "UNDO"}

    action: bpy.props.EnumProperty(items=[(key, key, "") for key in ("ADD", "EDIT", "REMOVE", "UP", "DOWN")])
    index: bpy.props.IntProperty(default=-1)
    rule: bpy.props.EnumProperty(name="Selection", items=[(key, key, "") for key in
        schema.enum_values(schema.properties(schema.definition("extraRule"))["rule"])])
    listed: bpy.props.BoolProperty(name="Set extra list", description="Preserve an explicit list, including an empty list")
    count: bpy.props.IntProperty(name="Extra count", min=0, max=3)
    first: bpy.props.IntProperty(name="First extra", default=1, min=1, max=6)
    second: bpy.props.IntProperty(name="Second extra", default=2, min=1, max=6)
    third: bpy.props.IntProperty(name="Third extra", default=3, min=1, max=6)
    target: bpy.props.StringProperty(options={"HIDDEN"})
    expected: bpy.props.StringProperty(options={"HIDDEN"})

    @classmethod
    def poll(cls, context):
        return context.window_manager.gtasa_category == "vehicles" and gtasa_data.root_object(context) is not None

    def invoke(self, context, event):
        root = gtasa_data.root_object(context)
        self.target = root.name
        entries = gtasa_data.get(root, ("extraRules",), [])
        self.expected = json.dumps(entries, sort_keys=True)
        try:
            upgrade_setup.check(entries, schema.asset_definition("vehicle")["properties"]["extraRules"], "extraRules")
            if self.action == "EDIT":
                if not 0 <= self.index < len(entries):
                    raise ValueError("The extra rule no longer exists")
                entry = entries[self.index]
                self.rule = entry["rule"]
                self.listed = "extras" in entry
                extras = entry.get("extras", [])
                self.count = len(extras)
                for key, value in zip(("first", "second", "third"), extras):
                    setattr(self, key, value)
        except ValueError as error:
            self.report({"ERROR"}, str(error))
            return {"CANCELLED"}
        if self.action in ("ADD", "EDIT"):
            return context.window_manager.invoke_props_dialog(self, width=440)
        return self.execute(context)

    def draw(self, context):
        self.layout.prop(self, "rule")
        self.layout.prop(self, "listed")
        if self.listed:
            self.layout.prop(self, "count")
            for key in ("first", "second", "third")[:self.count]:
                self.layout.prop(self, key)
        if self.rule == "fullRandom":
            self.layout.label(text="fullRandom ignores the stored extra list")
        self.layout.label(text="Indices refer to extra components numbered 1-6")

    def execute(self, context):
        root = context.scene.objects.get(self.target) if self.target else gtasa_data.root_object(context)
        try:
            if root is None:
                raise ValueError("The vehicle root no longer exists in this scene")
            if self.expected and self.expected != json.dumps(gtasa_data.get(root, ("extraRules",), []), sort_keys=True):
                raise ValueError("Extra rules changed while editing; reopen the dialog")
            entry = {"rule": self.rule}
            if self.listed:
                entry["extras"] = [self.first, self.second, self.third][:self.count]
            change(root, self.action, self.index, entry)
        except ValueError as error:
            self.report({"ERROR"}, str(error))
            return {"CANCELLED"}
        return {"FINISHED"}


def draw(layout, root):
    box = layout.box()
    box.label(text="Extra selection rules (A then B)")
    entries = gtasa_data.get(root, ("extraRules",), [])
    try:
        upgrade_setup.check(entries, schema.asset_definition("vehicle")["properties"]["extraRules"], "extraRules")
    except ValueError:
        box.label(text="Invalid extra rules; repair the custom property", icon="ERROR")
        return
    if not entries:
        box.label(text="No rules: stock random selection")
    for index, entry in enumerate(entries):
        row = box.row(align=True)
        row.label(text=("A: " if index == 0 else "B: ") + entry["rule"])
        for action, icon in (("EDIT", "GREASEPENCIL"), ("UP", "TRIA_UP"), ("DOWN", "TRIA_DOWN"), ("REMOVE", "X")):
            button = row.row(align=True)
            button.enabled = not ((action == "UP" and index == 0) or (action == "DOWN" and index == len(entries) - 1))
            op = button.operator("gtasa.extra_rule", text="", icon=icon)
            op.action, op.index, op.target = action, index, root.name
        box.label(text="Extras: " + (", ".join(map(str, entry["extras"])) if entry.get("extras") else "none"))
    row = box.row()
    row.enabled = len(entries) < 2
    op = row.operator("gtasa.extra_rule", text="Add Extra Rule", icon="ADD")
    op.action, op.target = "ADD", root.name


def register():
    bpy.utils.register_class(GTASA_OT_extra_rule)


def unregister():
    bpy.utils.unregister_class(GTASA_OT_extra_rule)
