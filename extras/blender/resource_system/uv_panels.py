"""Dialogs and paged controls for material UV animations."""

import json

import bpy

from . import asset_users, gtasa_data, uv_editor


def resolve(context, target, expected):
    material = bpy.data.materials.get(target) if target else gtasa_data.owner("material", context)
    if material is None or not asset_users.users(context.scene.objects, material):
        raise ValueError("The edited material is no longer used in this scene")
    if expected and expected != json.dumps(gtasa_data.get(material, ("uvAnimations",), []), sort_keys=True):
        raise ValueError("UV animations changed while editing; reopen the dialog")
    return material


class GTASA_OT_uv_animation(bpy.types.Operator):
    """Edit animation metadata while retaining original key data"""
    bl_idname = "gtasa.uv_animation"
    bl_label = "UV Animation"
    bl_options = {"REGISTER", "UNDO"}
    action: bpy.props.EnumProperty(items=[(value, value, "") for value in ("ADD", "EDIT", "REMOVE", "UP", "DOWN")])
    index: bpy.props.IntProperty(default=-1)
    animation_name: bpy.props.StringProperty(name="Name", default="uv_animation", maxlen=31)
    explicit_slot: bpy.props.BoolProperty(name="Set slot")
    slot: bpy.props.IntProperty(name="Slot", min=0, max=7)
    explicit_duration: bpy.props.BoolProperty(name="Set duration")
    explicit_interpolation: bpy.props.BoolProperty(name="Set interpolation")
    interpolation: bpy.props.EnumProperty(name="Interpolation", items=[("parameter", "parameter", ""), ("linear", "linear", "")])
    duration: bpy.props.FloatProperty(name="Duration (seconds)", min=0., default=1.)
    target: bpy.props.StringProperty(options={"HIDDEN"})
    expected: bpy.props.StringProperty(options={"HIDDEN"})
    original: bpy.props.StringProperty(options={"HIDDEN"})
    baseline: bpy.props.FloatProperty(options={"HIDDEN"})

    def invoke(self, context, event):
        try:
            material = resolve(context, self.target, "")
            self.target = material.name
            values = uv_editor.animations(material)
            self.expected = json.dumps(values, sort_keys=True)
            if self.action == "EDIT":
                if not 0 <= self.index < len(values):
                    raise ValueError("The UV animation no longer exists")
                entry = values[self.index]
                self.animation_name = entry["name"]
                self.explicit_slot, self.slot = "slot" in entry, entry.get("slot", self.index)
                self.explicit_duration = "duration" in entry
                self.explicit_interpolation = "interpolation" in entry
                self.interpolation = entry.get("interpolation", "parameter")
                self.duration = entry.get("duration", 1.)
                self.original, self.baseline = json.dumps(entry), self.duration
            elif self.action == "ADD":
                used = {entry.get("slot", i) for i, entry in enumerate(values)}
                self.slot = next((i for i in range(8) if i not in used), 0)
                self.explicit_slot = True
        except ValueError as error:
            self.report({"ERROR"}, str(error))
            return {"CANCELLED"}
        return context.window_manager.invoke_props_dialog(self) if self.action in ("ADD", "EDIT") else self.execute(context)

    def draw(self, context):
        self.layout.prop(self, "animation_name")
        for enabled, value in (("explicit_slot", "slot"), ("explicit_duration", "duration"), ("explicit_interpolation", "interpolation")):
            self.layout.prop(self, enabled)
            if getattr(self, enabled):
                self.layout.prop(self, value)
        self.layout.label(text="Changing interpolation does not convert existing keys")

    def execute(self, context):
        try:
            material = resolve(context, self.target, self.expected)
            entry = {"name": self.animation_name}
            if self.explicit_interpolation:
                entry["interpolation"] = self.interpolation
            if self.explicit_slot:
                entry["slot"] = self.slot
            if self.explicit_duration:
                original = json.loads(self.original) if self.original else {}
                entry["duration"] = original.get("duration", self.duration) if self.duration == self.baseline else self.duration
            uv_editor.metadata(material, self.action, self.index, entry)
        except ValueError as error:
            self.report({"ERROR"}, str(error))
            return {"CANCELLED"}
        return {"FINISHED"}


class GTASA_OT_uv_key(bpy.types.Operator):
    """Edit one stored parameter key without rounding unchanged fields"""
    bl_idname = "gtasa.uv_key"
    bl_label = "UV Animation Key"
    bl_options = {"REGISTER", "UNDO"}
    action: bpy.props.EnumProperty(items=[(value, value, "") for value in ("ADD", "EDIT", "REMOVE", "CLEAR", "IDENTITY")])
    animation: bpy.props.IntProperty(default=0)
    index: bpy.props.IntProperty(default=-1)
    time: bpy.props.FloatProperty(name="Time (seconds)", min=0.)
    uv: bpy.props.FloatVectorProperty(name="Stored UV values", size=6, default=uv_editor.IDENTITY)
    target: bpy.props.StringProperty(options={"HIDDEN"})
    expected: bpy.props.StringProperty(options={"HIDDEN"})
    original: bpy.props.StringProperty(options={"HIDDEN"})
    baseline: bpy.props.StringProperty(options={"HIDDEN"})

    def invoke(self, context, event):
        try:
            material = resolve(context, self.target, "")
            self.target = material.name
            values = uv_editor.animations(material)
            self.expected = json.dumps(values, sort_keys=True)
            if not 0 <= self.animation < len(values):
                raise ValueError("The UV animation no longer exists")
            keys = values[self.animation].get("keys", [])
            if self.action == "EDIT":
                if not 0 <= self.index < len(keys):
                    raise ValueError("The UV key no longer exists")
                entry = keys[self.index]
                self.time, self.uv = entry["time"], entry["uv"]
                self.original = json.dumps(entry)
                self.baseline = json.dumps({"time": self.time, "uv": list(self.uv)})
            elif self.action == "ADD":
                self.uv = uv_editor.LINEAR_IDENTITY if values[self.animation].get("interpolation") == "linear" else uv_editor.IDENTITY
                if self.index < 0:
                    self.time = keys[-1]["time"] + 1. if keys else 0.
                elif self.index < len(keys):
                    self.time = keys[self.index]["time"]
        except ValueError as error:
            self.report({"ERROR"}, str(error))
            return {"CANCELLED"}
        return context.window_manager.invoke_props_dialog(self, width=460) if self.action in ("ADD", "EDIT") else self.execute(context)

    def draw(self, context):
        self.layout.prop(self, "time")
        self.layout.prop(self, "uv")

    def execute(self, context):
        try:
            material = resolve(context, self.target, self.expected)
            entry = {"time": self.time, "uv": list(self.uv)}
            if self.original and self.baseline:
                original, baseline = json.loads(self.original), json.loads(self.baseline)
                if entry["time"] == baseline["time"]:
                    entry["time"] = original["time"]
                entry["uv"] = [old if current == loaded else current
                    for current, loaded, old in zip(entry["uv"], baseline["uv"], original["uv"])]
            uv_editor.key(material, self.animation, self.action, self.index, entry)
        except ValueError as error:
            self.report({"ERROR"}, str(error))
            return {"CANCELLED"}
        return {"FINISHED"}


def button(layout, operator, material, action, animation, index=-1, text="", icon="NONE"):
    op = layout.operator(operator, text=text, icon=icon)
    op.target, op.action = material.name, action
    if operator == "gtasa.uv_key":
        op.animation = animation
    else:
        op.index = animation
    if index >= 0:
        op.index = index


def draw(layout, material):
    box = layout.box()
    box.label(text="UV animations")
    try:
        values = uv_editor.animations(material)
    except ValueError as error:
        box.label(text=str(error), icon="ERROR")
        return
    page = bpy.context.window_manager.gtasa_uv_key_page
    box.prop(bpy.context.window_manager, "gtasa_uv_key_page", text="Key page (32 per page)")
    for animation, entry in enumerate(values):
        group = box.box()
        row = group.row(align=True)
        row.label(text=entry["name"] + "; slot " + str(entry.get("slot", animation)))
        for action, icon in (("EDIT", "GREASEPENCIL"), ("UP", "TRIA_UP"), ("DOWN", "TRIA_DOWN"), ("REMOVE", "X")):
            button(row, "gtasa.uv_animation", material, action, animation, icon=icon)
        keys = entry.get("keys", [])
        if not keys:
            group.label(text="Name-only engine placeholder")
            button(group, "gtasa.uv_key", material, "IDENTITY", animation, text="Create Identity Keys")
        for index in range(page * 32, min(len(keys), (page + 1) * 32)):
            row = group.row(align=True)
            row.label(text="Key " + str(index) + "; time " + str(keys[index]["time"]))
            for action, icon in (("EDIT", "GREASEPENCIL"), ("ADD", "ADD"), ("REMOVE", "X")):
                button(row, "gtasa.uv_key", material, action, animation, index, icon=icon)
        group.label(text=str(len(keys)) + " stored keys")
        button(group, "gtasa.uv_key", material, "ADD", animation, text="Append Key", icon="ADD")
        if keys:
            button(group, "gtasa.uv_key", material, "CLEAR", animation, text="Clear Keys (Placeholder)")
    row = box.row()
    row.enabled = len(values) < 8
    button(row, "gtasa.uv_animation", material, "ADD", -1, text="Add UV Animation", icon="ADD")


def register():
    bpy.types.WindowManager.gtasa_uv_key_page = bpy.props.IntProperty(default=0, min=0)
    bpy.utils.register_class(GTASA_OT_uv_animation)
    bpy.utils.register_class(GTASA_OT_uv_key)


def unregister():
    bpy.utils.unregister_class(GTASA_OT_uv_key)
    bpy.utils.unregister_class(GTASA_OT_uv_animation)
    del bpy.types.WindowManager.gtasa_uv_key_page
