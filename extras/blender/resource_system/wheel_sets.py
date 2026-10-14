"""Typed wheel-set membership editing on upgrade roots."""

import json

import bpy

from . import gtasa_data, schema, upgrade_setup


def change(root, action, index=-1, number=0, position=None):
    values = gtasa_data.read(root) or {}
    if values.get("role") != "root" or values.get("slot") != "wheel":
        raise ValueError("Choose a wheel upgrade root")
    entries = values.get("wheelSets", [])
    rule = schema.asset_definition("upgrade")["properties"]["wheelSets"]
    if entries:
        upgrade_setup.check(entries, rule, "wheelSets")
    elif type(entries) is not list:
        raise ValueError("wheelSets must be an array")
    entries = [dict(entry) for entry in entries]
    if action in ("ADD", "EDIT"):
        entry = {"set": number}
        if position is not None:
            entry["position"] = position
        upgrade_setup.check(entry, rule["items"], "wheelSets")
        if any(old["set"] == number for i, old in enumerate(entries) if action == "ADD" or i != index):
            raise ValueError("The wheel is already in this set")
    if action == "ADD":
        entries.append(entry)
    else:
        if not 0 <= index < len(entries):
            raise ValueError("The wheel-set entry no longer exists")
        if action == "EDIT":
            entries[index] = entry
        elif action == "REMOVE":
            if len(entries) == 1:
                raise ValueError("A wheel upgrade needs at least one set")
            entries.pop(index)
        elif action in ("UP", "DOWN"):
            other = index + (-1 if action == "UP" else 1)
            if not 0 <= other < len(entries):
                raise ValueError("The entry is already at the end of the list")
            entries[index], entries[other] = entries[other], entries[index]
        else:
            raise ValueError("Unknown wheel-set action")
    upgrade_setup.check(entries, rule, "wheelSets")
    gtasa_data.put(root, ("wheelSets",), entries)


class GTASA_OT_wheel_set(bpy.types.Operator):
    """Edit which wheel sets offer this upgrade"""
    bl_idname = "gtasa.wheel_set"
    bl_label = "Wheel Set Membership"
    bl_options = {"REGISTER", "UNDO"}

    action: bpy.props.EnumProperty(items=[(key, key, "") for key in ("ADD", "EDIT", "REMOVE", "UP", "DOWN")])
    index: bpy.props.IntProperty(default=-1)
    number: bpy.props.IntProperty(name="Wheel set", min=0, max=3)
    ordered: bpy.props.BoolProperty(name="Set menu position", description="Unset entries follow explicitly positioned wheels")
    position: bpy.props.IntProperty(name="Position", min=0, max=14)
    target: bpy.props.StringProperty(options={"HIDDEN"})
    expected: bpy.props.StringProperty(options={"HIDDEN"})

    @classmethod
    def poll(cls, context):
        root = gtasa_data.root_object(context)
        return (context.window_manager.gtasa_category == "vehicles/upgrades"
                and gtasa_data.get(root, ("slot",)) == "wheel")

    def invoke(self, context, event):
        root = gtasa_data.root_object(context)
        self.target = root.name
        entries = gtasa_data.get(root, ("wheelSets",), [])
        self.expected = json.dumps(entries, sort_keys=True)
        if entries:
            try:
                rule = schema.asset_definition("upgrade")["properties"]["wheelSets"]
                upgrade_setup.check(entries, rule, "wheelSets")
            except ValueError as error:
                self.report({"ERROR"}, str(error))
                return {"CANCELLED"}
        if self.action == "EDIT" and type(entries) is list and 0 <= self.index < len(entries):
            entry = entries[self.index]
            self.number = entry.get("set", 0)
            self.ordered = "position" in entry
            self.position = entry.get("position", 0)
        elif self.action == "ADD" and type(entries) is list:
            used = {entry.get("set") for entry in entries if type(entry) is dict}
            self.number = next((number for number in range(4) if number not in used), 0)
        if self.action in ("ADD", "EDIT"):
            return context.window_manager.invoke_props_dialog(self)
        return self.execute(context)

    def draw(self, context):
        self.layout.prop(self, "number")
        self.layout.prop(self, "ordered")
        if self.ordered:
            self.layout.prop(self, "position")

    def execute(self, context):
        root = context.scene.objects.get(self.target) if self.target else gtasa_data.root_object(context)
        if root is None:
            self.report({"ERROR"}, "The edited wheel root no longer exists in this scene")
            return {"CANCELLED"}
        if self.expected and self.expected != json.dumps(gtasa_data.get(root, ("wheelSets",), []), sort_keys=True):
            self.report({"ERROR"}, "Wheel-set data changed while editing; reopen the dialog")
            return {"CANCELLED"}
        try:
            change(root, self.action, self.index, self.number, self.position if self.ordered else None)
        except ValueError as error:
            self.report({"ERROR"}, str(error))
            return {"CANCELLED"}
        return {"FINISHED"}


def draw(layout, root):
    if gtasa_data.get(root, ("slot",)) != "wheel":
        return
    box = layout.box()
    box.label(text="Wheel sets")
    entries = gtasa_data.get(root, ("wheelSets",), [])
    if type(entries) is not list or any(type(entry) is not dict for entry in entries):
        box.label(text="Invalid wheel-set data; repair it before editing", icon="ERROR")
        return
    for index, entry in enumerate(entries):
        row = box.row(align=True)
        label = "Set " + str(entry.get("set", "?"))
        label += "; position " + str(entry["position"]) if "position" in entry else "; automatic position"
        row.label(text=label)
        for action, icon in (("EDIT", "GREASEPENCIL"), ("UP", "TRIA_UP"), ("DOWN", "TRIA_DOWN"), ("REMOVE", "X")):
            button = row.row(align=True)
            button.enabled = not ((action == "UP" and index == 0) or
                                  (action == "DOWN" and index == len(entries) - 1) or
                                  (action == "REMOVE" and len(entries) == 1))
            op = button.operator("gtasa.wheel_set", text="", icon=icon)
            op.action, op.index, op.target = action, index, root.name
    row = box.row()
    row.enabled = len(entries) < 4
    op = row.operator("gtasa.wheel_set", text="Add Wheel Set", icon="ADD")
    op.action, op.target = "ADD", root.name


def register():
    bpy.utils.register_class(GTASA_OT_wheel_set)


def unregister():
    bpy.utils.unregister_class(GTASA_OT_wheel_set)
