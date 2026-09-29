# The "GTA SA" sidebar tab of the 3D viewport: the gtasa data of the active
# object, its mesh and its active material, drawn from the schema.

import bpy

from . import gtasa_data
from . import proxies
from . import schema

# Node keys shown only with a matching role.
ROLE_KEYS = {
    "dummy": ("dummy",),
    "upgradeSlot": ("upgradeMount",),
    "formatVersion": ("root",),
    "collisionBounds": ("root",),
    "floatKeys": ("root",),
    "breakable": ("breakable",),
    "motion": ("mainRotor", "tailRotor", "propeller"),
}
# Node sections: data objects that make the node a collision shape or 2dfx.
SECTIONS = ("collision", "corona", "effect")


def _path_text(path):
    return ".".join(path)


class GTASA_OT_add_key(bpy.types.Operator):
    """Add this GTA SA key with valid default values"""
    bl_idname = "gtasa.add_key"
    bl_label = "Add"
    bl_options = {"REGISTER", "UNDO"}

    owner: bpy.props.StringProperty()
    path: bpy.props.StringProperty()

    def execute(self, context):
        datablock = gtasa_data.owner(self.owner, context)
        if datablock is None:
            return {"CANCELLED"}
        path = tuple(self.path.split(".")) if self.path else ()
        node = schema.definition(gtasa_data.DEFINITIONS[self.owner])
        for key in path:
            node = schema.properties(node)[key]
        if not path:
            gtasa_data.write(datablock, gtasa_data.read(datablock) or {})
            return {"FINISHED"}

        def change(parent):
            value = schema.default_value(node)
            for key in list(value) if isinstance(value, dict) else ():
                schema.apply_rules(node, value, key)
            parent[path[-1]] = value
            parent_node = schema.definition(gtasa_data.DEFINITIONS[self.owner])
            for key in path[:-1]:
                parent_node = schema.properties(parent_node)[key]
            removed = schema.apply_rules(parent_node, parent, path[-1])
            if removed:
                self.report({"INFO"}, "removed " + ", ".join(removed) + " (not allowed with " +
                            path[-1] + ")")

        gtasa_data.update(datablock, path[:-1], change)
        return {"FINISHED"}


class GTASA_OT_clear_key(bpy.types.Operator):
    """Remove this GTA SA key"""
    bl_idname = "gtasa.clear_key"
    bl_label = "Clear"
    bl_options = {"REGISTER", "UNDO"}

    owner: bpy.props.StringProperty()
    path: bpy.props.StringProperty()

    def execute(self, context):
        datablock = gtasa_data.owner(self.owner, context)
        if datablock is None:
            return {"CANCELLED"}
        if not self.path:
            if gtasa_data.KEY in datablock.keys():
                del datablock[gtasa_data.KEY]
            return {"FINISHED"}
        gtasa_data.remove(datablock, tuple(self.path.split(".")))
        return {"FINISHED"}


def _button(layout, operator, owner, path, text="", icon="NONE"):
    op = layout.operator(operator, text=text, icon=icon)
    op.owner = owner
    op.path = _path_text(path)


def draw_group(layout, group, owner, datablock, path, skip=()):
    """One row per schema property of the group; nested objects as boxes
    that exist only when their key is set."""
    definition = group.gtasa_schema
    for key, child in schema.properties(definition).items():
        if key in skip:
            continue
        child_path = path + (key,)
        present = gtasa_data.has(datablock, child_path)
        child_kind = schema.kind(child)
        if child_kind == "object":
            if not present:
                _button(layout, "gtasa.add_key", owner, child_path, "Add " + key, "ADD")
                continue
            box = layout.box()
            row = box.row()
            row.label(text=key)
            _button(row, "gtasa.clear_key", owner, child_path, icon="X")
            draw_object(box, getattr(group, proxies.identifier(key)), owner, datablock,
                        child_path)
            continue
        if child_kind == "unsupported":
            if present:
                layout.label(text=key + ": kept as is (edit as a custom property)")
            continue
        row = layout.row(align=True)
        if child_kind == "flags":
            column = row.column()
            column.label(text=key)
            column.prop(group, proxies.identifier(key))
        else:
            row.prop(group, proxies.identifier(key), text=key)
        if present:
            _button(row, "gtasa.clear_key", owner, child_path, icon="X")


def draw_object(layout, group, owner, datablock, path):
    draw_group(layout, group, owner, datablock, path)
    values = gtasa_data.get(datablock, path, {}) or {}
    for value, _ in proxies_variants(group):
        if values.get("type") == value:
            draw_group(layout, getattr(group, "variant_" + value), owner, datablock, path,
                       skip=("type",))


def proxies_variants(group):
    names = getattr(type(group), "__annotations__", {})
    return [(name[len("variant_"):], name) for name in names if name.startswith("variant_")]


def draw_unknown(layout, datablock, definition):
    values = gtasa_data.read(datablock) or {}
    unknown = schema.unknown_keys(definition, values)
    if unknown:
        layout.label(text="Unknown keys (ignored): " + ", ".join(unknown), icon="ERROR")


class GTASA_PT_base(bpy.types.Panel):
    bl_space_type = "VIEW_3D"
    bl_region_type = "UI"
    bl_category = "GTA SA"


class GTASA_PT_object(GTASA_PT_base):
    bl_idname = "GTASA_PT_object"
    bl_label = "Node"

    def draw(self, context):
        layout = self.layout
        obj = gtasa_data.owner("object", context)
        if obj is None:
            layout.label(text="No active object")
            return
        layout.label(text=obj.name, icon="OBJECT_DATA")
        if gtasa_data.read(obj) is None:
            layout.label(text="Not a frame: no GTA SA data")
            _button(layout, "gtasa.add_key", "object", (), "Add GTA SA data", "ADD")
            return
        group = context.window_manager.gtasa_object
        role = gtasa_data.get(obj, ("role",))
        hidden = [k for k, roles in ROLE_KEYS.items() if role not in roles]
        draw_group(layout, group, "object", obj, (), skip=tuple(hidden) + SECTIONS)
        for key in SECTIONS:
            if not gtasa_data.has(obj, (key,)):
                _button(layout, "gtasa.add_key", "object", (key,), "Make " + key, "ADD")
                continue
            box = layout.box()
            row = box.row()
            row.label(text=key)
            _button(row, "gtasa.clear_key", "object", (key,), icon="X")
            draw_object(box, getattr(group, key), "object", obj, (key,))
        draw_unknown(layout, obj, group.gtasa_schema)
        _button(layout, "gtasa.clear_key", "object", (), "Remove GTA SA data", "TRASH")


class GTASA_PT_mesh(GTASA_PT_base):
    bl_idname = "GTASA_PT_mesh"
    bl_label = "Mesh"
    bl_options = {"DEFAULT_CLOSED"}

    def draw(self, context):
        mesh = gtasa_data.owner("mesh", context)
        if mesh is None:
            self.layout.label(text="No mesh")
            return
        self.layout.label(text=mesh.name, icon="MESH_DATA")
        group = context.window_manager.gtasa_mesh
        draw_group(self.layout, group, "mesh", mesh, ())
        draw_unknown(self.layout, mesh, group.gtasa_schema)


class GTASA_PT_material(GTASA_PT_base):
    bl_idname = "GTASA_PT_material"
    bl_label = "Material"

    def draw(self, context):
        material = gtasa_data.owner("material", context)
        if material is None:
            self.layout.label(text="No active material")
            return
        self.layout.label(text=material.name, icon="MATERIAL")
        group = context.window_manager.gtasa_material
        draw_group(self.layout, group, "material", material, ())
        draw_unknown(self.layout, material, group.gtasa_schema)


class GTASA_PT_tools(GTASA_PT_base):
    bl_idname = "GTASA_PT_tools"
    bl_label = "Export and Check"

    def draw(self, context):
        column = self.layout.column(align=True)
        column.operator("import_scene.gtasa_glb", icon="IMPORT")
        column.operator("export_scene.gtasa_glb", icon="EXPORT")
        column.operator("gtasa.check_scene", icon="VIEWZOOM")
        column.operator("gtasa.validate_file", icon="CHECKMARK")


classes = (GTASA_OT_add_key, GTASA_OT_clear_key, GTASA_PT_object, GTASA_PT_mesh,
           GTASA_PT_material, GTASA_PT_tools)


def register():
    for cls in classes:
        bpy.utils.register_class(cls)


def unregister():
    for cls in reversed(classes):
        bpy.utils.unregister_class(cls)
