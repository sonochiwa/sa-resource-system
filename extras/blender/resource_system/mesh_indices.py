"""Typed mesh material-position and used-joint list controls."""

import json

import bpy

from . import gtasa_data, mesh_export_plan, schema, upgrade_setup

FIELDS = ("materialSlots", "usedJoints")


def validate(field, values, plan=None):
    if field not in FIELDS:
        raise ValueError("Choose materialSlots or usedJoints")
    upgrade_setup.check(values, schema.properties(schema.definition("mesh"))[field], field)
    if not values:
        return  # The loader treats an empty list as its default.
    if field == "materialSlots":
        count = plan["primitive_count"] if plan else len(values)
        if len(values) != count or sorted(values) != list(range(count)):
            raise ValueError("Material positions must list each exported primitive position once")
    elif plan is not None:
        if not plan["joint_count"]:
            raise ValueError("Used joints belong to an exported skinned mesh")
        if any(index >= plan["joint_count"] for index in values):
            raise ValueError("Used joints must be indices into this export's skin joint list")
        if set(plan["used"]) - set(values):
            raise ValueError("Every joint with a positive exported weight must remain listed")


def change(mesh, field, action, index=-1, value=0, plan=None):
    if field not in FIELDS:
        raise ValueError("Choose materialSlots or usedJoints")
    if action == "CLEAR":
        gtasa_data.remove(mesh, (field,))
        return
    if action == "DERIVE":
        if plan is None:
            raise ValueError("Derive the plan from a current export first")
        if field == "usedJoints" and not plan["joint_count"]:
            raise ValueError("Used joints belong to an exported skinned mesh")
        values = list(range(plan["primitive_count"])) if field == "materialSlots" else plan["used"][:]
    else:
        values = gtasa_data.get(mesh, (field,))
        if values is None:
            raise ValueError("Derive or add this mesh list first")
        validate(field, values)
        values = values[:]
        if action == "CHECK":
            if plan is None:
                raise ValueError("Check the current export plan first")
        elif action == "ADD" and field == "usedJoints":
            if plan is None:
                raise ValueError("Check the exported skin before adding joints")
            if not values:
                values = plan["used"][:]
            values.append(value)
        else:
            if not 0 <= index < len(values):
                raise ValueError("The mesh index entry no longer exists")
            if action in ("UP", "DOWN"):
                other = index + (-1 if action == "UP" else 1)
                if not 0 <= other < len(values):
                    raise ValueError("The index is already at the end of the list")
                values[index], values[other] = values[other], values[index]
            elif action == "REMOVE" and field == "usedJoints":
                if plan is None:
                    raise ValueError("Check the exported skin before removing joints")
                if values[index] in plan["used"]:
                    raise ValueError("Every joint with a positive exported weight must remain listed")
                values.pop(index)
            elif action == "SWAP" and field == "materialSlots":
                if value not in values:
                    raise ValueError("Choose an existing material-list position")
                other = values.index(value)
                values[index], values[other] = values[other], values[index]
            else:
                raise ValueError("This action is not available for this mesh list")
    validate(field, values, plan)
    if action != "CHECK":
        gtasa_data.put(mesh, (field,), values)


class GTASA_OT_mesh_indices(bpy.types.Operator):
    """Edit ordered mesh metadata from the actual exported primitive/skin plan"""
    bl_idname = "gtasa.mesh_indices"
    bl_label = "Mesh Index List"
    bl_options = {"REGISTER", "UNDO"}
    field: bpy.props.EnumProperty(items=[(value, value, "") for value in FIELDS])
    action: bpy.props.EnumProperty(items=[(value, value, "") for value in ("DERIVE", "CHECK", "CLEAR", "ADD", "REMOVE", "UP", "DOWN", "SWAP")])
    index: bpy.props.IntProperty(default=-1)
    value: bpy.props.IntProperty(name="Position / skin joint index", min=0)
    target: bpy.props.StringProperty(options={"HIDDEN"})
    expected: bpy.props.StringProperty(options={"HIDDEN"})
    reference: bpy.props.StringProperty(options={"HIDDEN"})
    reference_page: bpy.props.IntProperty(name="Joint reference page (16 entries)", min=0)

    @classmethod
    def poll(cls, context):
        return context.mode == "OBJECT" and context.object is not None and context.object.type == "MESH"

    def invoke(self, context, event):
        mesh = context.object.data
        self.target = mesh.name
        self.expected = json.dumps(gtasa_data.get(mesh, (self.field,)), sort_keys=True)
        self.reference = ""
        if self.action == "ADD" and self.field == "usedJoints":
            try:
                plan = mesh_export_plan.snapshot(context, mesh)
                if not plan["joint_count"]:
                    raise ValueError("Choose an exported skinned mesh")
                self.reference = json.dumps(plan["joint_names"])
                listed = gtasa_data.get(mesh, (self.field,)) or plan["used"]
                self.value = next((index for index in range(plan["joint_count"]) if index not in listed), 0)
            except Exception as error:
                self.report({"ERROR"}, str(error))
                return {"CANCELLED"}
        if self.action in ("ADD", "SWAP"):
            return context.window_manager.invoke_props_dialog(self)
        return self.execute(context)

    def draw(self, context):
        self.layout.prop(self, "value")
        if self.field == "usedJoints":
            self.layout.label(text="This is an exported skin index, not a GTA bone ID")
            if self.reference:
                self.layout.prop(self, "reference_page")
                names = json.loads(self.reference)
                for index in range(self.reference_page * 16, min(len(names), (self.reference_page + 1) * 16)):
                    self.layout.label(text=str(index) + ": " + names[index])

    def execute(self, context):
        try:
            mesh = bpy.data.meshes.get(self.target) if self.target else context.object.data
            if mesh is None or not any(obj.type == "MESH" and obj.data == mesh for obj in context.scene.objects):
                raise ValueError("The edited mesh is no longer in this scene")
            if self.expected and self.expected != json.dumps(gtasa_data.get(mesh, (self.field,)), sort_keys=True):
                raise ValueError("Mesh indices changed while editing; reopen the dialog")
            needs_plan = self.action in ("DERIVE", "CHECK") or (self.field == "usedJoints" and self.action in ("ADD", "REMOVE"))
            plan = mesh_export_plan.snapshot(context, mesh) if needs_plan else None
            if plan is not None and self.reference and self.reference != json.dumps(plan["joint_names"]):
                raise ValueError("The exported skin joint list changed while editing; reopen the dialog")
            change(mesh, self.field, self.action, self.index, self.value, plan)
        except Exception as error:
            self.report({"ERROR"}, str(error))
            return {"CANCELLED"}
        if self.action == "CHECK":
            self.report({"INFO"}, "Mesh indices match the current export")
        return {"FINISHED"}


def button(layout, mesh, field, action, index=-1, text="", icon="NONE"):
    op = layout.operator("gtasa.mesh_indices", text=text, icon=icon)
    op.target, op.field, op.action, op.index = mesh.name, field, action, index


def draw(layout, mesh, field):
    box = layout.box()
    box.label(text="Material list positions" if field == "materialSlots" else "Used skin joints")
    values = gtasa_data.get(mesh, (field,))
    if values is None:
        box.label(text="Default export order" if field == "materialSlots" else "Default positive-weight joints")
    else:
        try:
            validate(field, values)
        except ValueError as error:
            box.label(text=str(error), icon="ERROR")
            values = []
        page = bpy.context.window_manager.gtasa_mesh_index_page
        box.prop(bpy.context.window_manager, "gtasa_mesh_index_page", text="Page (32 entries)")
        for index in range(page * 32, min(len(values), (page + 1) * 32)):
            row = box.row(align=True)
            row.label(text=str(index) + ": " + str(values[index]))
            for action, icon in (("UP", "TRIA_UP"), ("DOWN", "TRIA_DOWN")):
                button(row, mesh, field, action, index, icon=icon)
            action = "SWAP" if field == "materialSlots" else "REMOVE"
            button(row, mesh, field, action, index, icon="GREASEPENCIL" if action == "SWAP" else "X")
        if field == "usedJoints":
            button(box, mesh, field, "ADD", text="Add Unused Skin Joint", icon="ADD")
        button(box, mesh, field, "CHECK", text="Check Against Current Export", icon="CHECKMARK")
        button(box, mesh, field, "CLEAR", text="Use Loader Default", icon="X")
    button(box, mesh, field, "DERIVE", text="Derive From Current Export")


def register():
    bpy.types.WindowManager.gtasa_mesh_index_page = bpy.props.IntProperty(default=0, min=0)
    bpy.utils.register_class(GTASA_OT_mesh_indices)


def unregister():
    bpy.utils.unregister_class(GTASA_OT_mesh_indices)
    del bpy.types.WindowManager.gtasa_mesh_index_page
