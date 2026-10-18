# The "GTA SA" sidebar tab of the 3D viewport: the asset data on the root
# object, and the gtasa data of the active object, its mesh and its active
# material, drawn from the schema.

import bpy

from . import game_view
from . import clothing
from . import clothing_view
from . import gtasa_data
from . import ped_parts
from . import proxies
from . import schema
from . import scene_category
from . import scene_report
from . import wheel_sets
from . import texture_settings
from . import extra_rules
from . import uv_panels
from . import mesh_indices

# Node keys shown only with a matching role.
ROLE_KEYS = {
    "dummy": ("dummy",),
    "upgradeSlot": ("upgradeMount",),
    "collisionBounds": ("root",),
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
        node = gtasa_data.definition(self.owner)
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
            parent_node = gtasa_data.definition(self.owner)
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
    values = gtasa_data.get(datablock, path, {}) or {}
    hidden = set(skip) | schema.forbidden_keys(definition, values)
    for key, child in schema.properties(definition).items():
        if key in hidden:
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
            if owner == "asset_vehicle" and child_path == ("wheels", "model"):
                from . import vehicle_wheel
                vehicle_wheel.draw(layout, datablock)
                continue
            if owner == "mesh" and child_path in (("materialSlots",), ("usedJoints",)):
                mesh_indices.draw(layout, datablock, child_path[0])
                continue
            if owner == "material" and child_path == ("uvAnimations",):
                uv_panels.draw(layout, datablock)
                continue
            if owner == "asset_vehicle" and child_path == ("extraRules",):
                extra_rules.draw(layout, datablock)
                continue
            if owner.startswith("asset_") and child_path == ("textures",):
                texture_settings.draw(layout, datablock)
                continue
            if owner == "asset_upgrade" and child_path == ("wheelSets",):
                wheel_sets.draw(layout, datablock)
                continue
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


def draw_unknown(layout, datablock, definition, also_known=()):
    values = gtasa_data.read(datablock) or {}
    unknown = [k for k in schema.unknown_keys(definition, values) if k not in also_known]
    if unknown:
        layout.label(text="Unknown keys (ignored): " + ", ".join(unknown), icon="ERROR")


def asset_keys(context):
    """The asset keys the root's data may hold: its type's, or every type's
    while the type is not known."""
    type_name = gtasa_data.asset_type(context)
    names = (type_name,) if type_name else schema.ASSET_TYPES
    keys = set()
    for name in names:
        keys |= set(schema.asset_definition(name)["properties"])
    return keys


class GTASA_OT_set_object_type(bpy.types.Operator):
    """Make the root's data another type of world object: add the keys it needs, drop others"""
    bl_idname = "gtasa.set_object_type"
    bl_label = "Object Type"
    bl_options = {"REGISTER", "UNDO"}

    type: bpy.props.EnumProperty(items=[(t, t, "") for t in schema.OBJECT_TYPES])

    def execute(self, context):
        root = gtasa_data.root_object(context)
        if root is None:
            return {"CANCELLED"}
        target = schema.asset_definition(self.type)
        allowed = set(target["properties"]) | schema.node_keys()
        removed = []

        def change(data):
            for key in [k for k in data if k not in allowed and not k.startswith("gltf2_")]:
                del data[key]
                removed.append(key)
            for key in target["required"]:
                if key not in data:
                    data[key] = schema.default_value(target["properties"][key])

        gtasa_data.update(root, (), change)
        if removed:
            self.report({"INFO"}, "removed " + ", ".join(removed))
        return {"FINISHED"}


class GTASA_PT_base(bpy.types.Panel):
    bl_space_type = "VIEW_3D"
    bl_region_type = "UI"
    bl_category = "GTA SA"


class GTASA_PT_asset(GTASA_PT_base):
    bl_idname = "GTASA_PT_asset"
    bl_label = "Asset"

    def draw(self, context):
        layout = self.layout
        layout.prop(context.window_manager, "gtasa_category", text="Folder")
        tools = layout.column(align=True)
        tools.operator("gtasa.new_object", icon="ADD")
        tools.operator("gtasa.reference_template", icon="IMPORT")
        tools.operator("gtasa.prepare_clothing", icon="MOD_CLOTH")
        tools.operator("gtasa.transfer_weights", icon="MOD_ARMATURE")
        tools.operator("gtasa.prepare_weapon", icon="MESH_DATA")
        tools.operator("gtasa.prepare_upgrade", icon="MOD_BUILD")
        root = gtasa_data.root_object(context)
        if root is None:
            layout.label(text="No object has role root", icon="ERROR")
            return
        layout.label(text=root.name, icon="OBJECT_DATA")
        type_name = gtasa_data.asset_type(context)
        if type_name is None:
            layout.label(text="Set the folder the glb goes in")
            return
        if type_name == "vehicle":
            layout.operator("gtasa.add_vehicle_component", icon="EMPTY_ARROWS")
            layout.operator("gtasa.attach_vehicle_members", icon="CONSTRAINT_BONE")
            layout.operator("gtasa.vehicle_damage_pair", icon="MOD_EXPLODE")
        row = layout.row()
        row.label(text="Type: " + type_name)
        if context.window_manager.gtasa_category == "objects":
            row.operator_menu_enum("gtasa.set_object_type", "type", text="Change")
        kind = gtasa_data.ASSET_PREFIX + type_name
        group = getattr(context.window_manager, "gtasa_" + kind)
        draw_group(layout, group, kind, root, ())
        draw_unknown(layout, root, group.gtasa_schema, schema.node_keys())


class GTASA_PT_ped_parts(GTASA_PT_base):
    bl_idname = "GTASA_PT_ped_parts"
    bl_label = "Ped Parts"

    @classmethod
    def poll(cls, context):
        return gtasa_data.asset_type(context) == "ped"

    def draw(self, context):
        layout = self.layout
        parts = ped_parts.parts(context.scene)
        rigs = {ped_parts.armature(obj) for obj in parts}
        if len(rigs) == 1 and None not in rigs:
            rig = next(iter(rigs))
            layout.label(text="Skeleton: " + rig.name, icon="ARMATURE_DATA")
        else:
            layout.label(text="Parts need one shared skeleton", icon="ERROR")
        layout.label(text="%d parts; all visible together" % len(parts))
        for obj in parts:
            layout.label(text=obj.name, icon="MESH_DATA")
        layout.operator("gtasa.check_scene", text="Check Ped Parts", icon="VIEWZOOM")
        layout.operator("gtasa.bind_ped_accessory", icon="BONE_DATA")
        layout.operator("export_scene.gtasa_glb", text="Export Ped GLB", icon="EXPORT")


class GTASA_PT_clothing(GTASA_PT_base):
    bl_idname = "GTASA_PT_clothing"
    bl_label = "CJ Clothing"

    @classmethod
    def poll(cls, context):
        return gtasa_data.asset_type(context) == "clothing"

    def draw(self, context):
        layout = self.layout
        for shape, objects in clothing.shapes(context.scene).items():
            layout.label(text=shape + ": " + (objects[0].name if len(objects) == 1 else
                                             "%d meshes; needs one" % len(objects)),
                         icon="MESH_DATA" if len(objects) == 1 else "ERROR")
        layout.label(text="Keep matching vertex IDs and topology")
        row = layout.row(align=True)
        for shape, label in (("normal", "Edit Normal"), ("fat", "Edit Fat"),
                             ("ripped", "Edit Muscle")):
            row.operator("gtasa.edit_clothing_shape", text=label).shape = shape
        textures = layout.box()
        textures.label(text="Preview texture dictionaries")
        for key in ("texture", "fat_texture", "muscle_texture"):
            textures.prop(context.window_manager, "gtasa_clothing_" + key)
        row = layout.row(align=True)
        record = clothing_view.state(context)
        mode = record.get("mode", "OFF") if record.get("scene") == context.scene.name else "OFF"
        for value, label in (("OFF", "Off"), ("normal", "Normal"), ("fat", "Fat"),
                             ("ripped", "Muscle"), ("BLEND", "Blend")):
            row.operator("gtasa.clothing_view", text=label, depress=mode == value).mode = value
        if mode == "BLEND":
            wm = context.window_manager
            layout.prop(wm, "gtasa_clothing_fat", slider=True)
            layout.prop(wm, "gtasa_clothing_muscle", slider=True)
            n, f, m = clothing_view.ratios(wm.gtasa_clothing_fat, wm.gtasa_clothing_muscle)
            layout.label(text="Normal %.0f%% / Fat %.0f%% / Muscle %.0f%%" % (n*100, f*100, m*100))
        layout.operator("gtasa.check_scene", text="Check Clothing", icon="VIEWZOOM")
        layout.operator("export_scene.gtasa_glb", text="Export Clothing GLB", icon="EXPORT")


class GTASA_PT_view(GTASA_PT_base):
    bl_idname = "GTASA_PT_view"
    bl_label = "View"

    def draw(self, context):
        layout = self.layout
        wm = context.window_manager
        layout.prop(wm, "gtasa_game_view", toggle=True, icon="HIDE_OFF")
        if wm.gtasa_game_view:
            for line in game_view.notes(context):
                layout.label(text=line, icon="INFO")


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
            layout.label(text="No GTA SA data")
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
        # The root's asset keys are the Asset panel's.
        draw_unknown(layout, obj, group.gtasa_schema,
                     asset_keys(context) if role == "root" else ())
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
        column.operator("gtasa.reuse_reference_textures", icon="TEXTURE")
        column.operator("gtasa.validate_file", icon="CHECKMARK")
        from . import placements
        placements.draw(self.layout, context)
        scene_report.draw(self.layout, context)


classes = (GTASA_OT_add_key, GTASA_OT_clear_key, GTASA_OT_set_object_type, GTASA_PT_asset,
           GTASA_PT_ped_parts, GTASA_PT_clothing, GTASA_PT_view, GTASA_PT_object, GTASA_PT_mesh,
           GTASA_PT_material, GTASA_PT_tools)


def register():
    # The category folder the scene's glb goes in, which gives the asset its
    # type; import and export set it from the file's path. The window-manager
    # control reads scene storage so saving and switching scenes keep it.
    bpy.types.WindowManager.gtasa_category = bpy.props.EnumProperty(
        name="Folder", description="The category folder of the glb, which decides its asset "
        "type (format.md 3)",
        items=[("NONE", "none", "Not an asset: a glb outside the category folders")] +
              [(folder, folder, "") for folder, _ in schema.CATEGORIES],
        get=scene_category.get, set=scene_category.set)
    for cls in classes:
        bpy.utils.register_class(cls)


def unregister():
    for cls in reversed(classes):
        bpy.utils.unregister_class(cls)
    del bpy.types.WindowManager.gtasa_category
