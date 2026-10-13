import json
import math
import os
import subprocess

import bpy

from . import gtasa_data, io_ops

_choices = {}
_empty = [("NONE", "Configure ResourceConverter and reopen", "")]


def description(context):
    root = gtasa_data.root_object(context)
    if root is None or gtasa_data.asset_type(context) != "vehicle":
        raise ValueError("Use a vehicle resource scene with one root")
    if sum(gtasa_data.get(obj, ("role",)) == "root" for obj in context.scene.objects) != 1:
        raise ValueError("The scene needs exactly one vehicle root")
    vehicle_type = gtasa_data.get(root, ("vehicleType",))
    exe = bpy.path.abspath(io_ops.preferences(context).converter_path)
    if not os.path.isfile(exe):
        raise ValueError("Set the ResourceConverter path in the add-on preferences")
    try:
        done = subprocess.run([exe, "describe-vehicle", str(vehicle_type)], capture_output=True,
                              text=True, errors="replace", timeout=10,
                              creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
    except (OSError, subprocess.TimeoutExpired) as error:
        raise ValueError("Cannot read vehicle roles from ResourceConverter: " + str(error)) from error
    if done.returncode:
        raise ValueError("ResourceConverter could not describe this vehicle type; use the "
                         "matching converter version and a supported vehicleType")
    try:
        result = json.loads(done.stdout)
    except ValueError as error:
        raise ValueError("ResourceConverter returned an unreadable vehicle description") from error
    if result.get("formatVersion") != 1 or result.get("vehicleType") != vehicle_type:
        raise ValueError("ResourceConverter returned an incompatible vehicle description")
    if not isinstance(result.get("entries"), list):
        raise ValueError("ResourceConverter description has no component entries")
    if result.get("hasExtras"):
        result["entries"] += [{"key": "extra%d" % index, "kind": "extra",
                               "data": {"role": "extra", "index": index}} for index in range(1, 7)]
    return result


def within(obj, root):
    while obj:
        if obj == root:
            return True
        obj = obj.parent
    return False


def identity(data, kind):
    keys = {"dummy": ("role", "dummy"), "mount": ("role", "upgradeSlot"),
            "extra": ("role", "index")}.get(kind, ("role", "side", "index", "motion"))
    result = tuple(data.get(key) for key in keys)
    if kind == "mount":
        result += (data.get("state") == "damaged",)
    return result


def add_component(context, key, table, parent_name=""):
    root = gtasa_data.root_object(context)
    if root is None or table["vehicleType"] != gtasa_data.get(root, ("vehicleType",)):
        raise ValueError("The vehicle type changed; reopen the component dialog")
    matches = [entry for entry in table["entries"] if entry["key"] == key]
    if len(matches) != 1:
        raise ValueError("Choose one component from the current vehicle table")
    entry = matches[0]
    expected = identity(entry["data"], entry["kind"])
    if any(identity(gtasa_data.read(obj) or {}, entry["kind"]) == expected
           for obj in context.scene.objects if within(obj, root)):
        raise ValueError("This component already exists; use its pivot and add mesh members")
    parent = context.scene.objects.get(parent_name) if parent_name else root
    if parent is None or not within(parent, root):
        raise ValueError("Choose a parent inside this vehicle's hierarchy")
    if parent.name not in context.view_layer.objects:
        raise ValueError("Enable the parent in this view layer before adding components")
    if entry["kind"] == "dummy":
        parent = root
    if entry["kind"] == "extra":
        chassis = next((obj for obj in context.scene.objects
                        if within(obj, root) and gtasa_data.get(obj, ("role",)) == "chassis"), root)
        parent = root if table.get("extrasUnderRoot") else chassis
    point = context.scene.cursor.location.copy()
    if any(not math.isfinite(value) for value in point):
        raise ValueError("The cursor position must be finite")
    try:
        local = parent.matrix_world.inverted() @ point
    except ValueError as error:
        raise ValueError("The parent transform must be invertible") from error
    if any(not math.isfinite(value) for value in local):
        raise ValueError("The component position must be finite in its parent's space")
    old_active = context.view_layer.objects.active
    selected = list(context.selected_objects)
    obj = bpy.data.objects.new(entry["key"], None)
    try:
        context.scene.collection.objects.link(obj)
        obj.parent = parent
        obj.location = local
        obj.empty_display_type = "ARROWS"
        gtasa_data.write(obj, entry["data"])
        for other in selected:
            other.select_set(False)
        obj.select_set(True)
        context.view_layer.objects.active = obj
        context.view_layer.update()
        return obj
    except Exception:
        bpy.data.objects.remove(obj, do_unlink=True)
        for other in selected:
            other.select_set(True)
        context.view_layer.objects.active = old_active
        raise


def choices(self, context):
    if not self.table_json:
        return _empty
    if self.table_json not in _choices:
        table = json.loads(self.table_json)
        _choices[self.table_json] = [(entry["key"], entry["key"],
            entry["kind"] + ("; main wheel mesh is copied to other wheels" if entry.get("mainWheel") else ""))
            for entry in table["entries"]]
    return _choices[self.table_json]


class GTASA_OT_add_vehicle_component(bpy.types.Operator):
    """Add a part pivot, dummy or tuning mount from the loader's vehicle class table"""
    bl_idname = "gtasa.add_vehicle_component"
    bl_label = "Add Vehicle Component"
    bl_options = {"REGISTER", "UNDO"}

    table_json: bpy.props.StringProperty(options={"HIDDEN", "SKIP_SAVE"})
    entry: bpy.props.EnumProperty(name="Component", items=choices)
    parent: bpy.props.StringProperty(name="Parent component")

    @classmethod
    def poll(cls, context):
        return context.mode == "OBJECT" and gtasa_data.asset_type(context) == "vehicle"

    def invoke(self, context, event):
        try:
            self.table_json = json.dumps(description(context))
        except (ValueError, RuntimeError) as error:
            self.report({"ERROR"}, str(error))
            return {"CANCELLED"}
        root = gtasa_data.root_object(context)
        self.parent = context.object.name if context.object and within(context.object, root) else root.name
        return context.window_manager.invoke_props_dialog(self, width=440)

    def draw(self, context):
        self.layout.prop(self, "entry")
        self.layout.prop_search(self, "parent", context.scene, "objects")
        self.layout.label(text="Placed at the 3D cursor; add geometry under part pivots")

    def execute(self, context):
        try:
            table = description(context)
            if self.table_json and json.loads(self.table_json).get("vehicleType") != table["vehicleType"]:
                raise ValueError("The vehicle type changed; reopen the component dialog")
            add_component(context, self.entry, table, self.parent)
        except (ValueError, RuntimeError, OSError, TypeError, KeyError) as error:
            self.report({"ERROR"}, str(error))
            return {"CANCELLED"}
        self.report({"INFO"}, "Component placed at the cursor; edit its position and "
                    "add mesh members under part pivots, then validate the vehicle")
        return {"FINISHED"}


def register():
    bpy.utils.register_class(GTASA_OT_add_vehicle_component)


def unregister():
    bpy.utils.unregister_class(GTASA_OT_add_vehicle_component)
