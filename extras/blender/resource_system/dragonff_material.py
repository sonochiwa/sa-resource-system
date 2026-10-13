import math

import bpy

from . import asset_users, gtasa_data

FIELDS = (
    "ambient", "diffuse", "specular", "tex_name", "tex_filters", "tex_u_addr", "tex_v_addr",
    "export_env_map", "env_map_tex", "env_map_coef", "env_map_fb_alpha",
    "export_bump_map", "bump_map_tex", "height_map_tex", "bump_map_intensity", "bump_dif_alpha",
    "export_dual_tex", "dual_tex", "dual_src_blend", "dual_dst_blend",
    "export_reflection", "reflection_scale_x", "reflection_scale_y", "reflection_offset_x",
    "reflection_offset_y", "reflection_intensity", "export_specular", "specular_texture",
    "specular_level", "export_animation", "force_dual_pass")


def number(props, key, default=None, positive=False):
    value = props.get(key, default)
    if (type(value) not in (int, float) or not math.isfinite(value)
            or abs(value) > 3.4028234663852886e38 or (positive and value < 0)):
        raise ValueError(key + " must be a finite" + (" non-negative" if positive else "") + " number")
    return value


def integer(props, key, default, maximum):
    value = props.get(key, default)
    if isinstance(value, str) and value.isascii() and value.isdecimal():
        value = int(value)
    if type(value) is not int or not 0 <= value <= maximum:
        raise ValueError(key + " must be an integer from 0 to " + str(maximum))
    return value


def enabled(props, key):
    value = props.get(key, False)
    if type(value) not in (bool, int) or value not in (0, 1):
        raise ValueError(key + " must be a boolean")
    return bool(value)


def texture(props, key):
    value = props.get(key, "")
    if not isinstance(value, str):
        raise ValueError(key + " must be a texture name")
    return value


def reflection(props):
    return {"scale": [number(props, "reflection_scale_x", 1), number(props, "reflection_scale_y", 1)],
            "transScale": [number(props, "reflection_offset_x", 1), number(props, "reflection_offset_y", 1)],
            "shininess": number(props, "reflection_intensity", .1, positive=True)}


def effects(props):
    env, bump, dual = (enabled(props, key) for key in
                       ("export_env_map", "export_bump_map", "export_dual_tex"))
    if dual and (env or bump):
        raise ValueError("dual texture cannot be combined with environment or bump mapping")
    if enabled(props, "export_animation") or enabled(props, "force_dual_pass"):
        raise ValueError("UV animation needs a separate conversion; its keys are not copied by this tool")
    values = {}
    if env:
        name = texture(props, "env_map_tex")
        values["envMap"] = {"mode": "wave" if name.startswith("x") else "camera",
                            "coefficient": number(props, "env_map_coef", 1, positive=True),
                            "framebufferAlpha": enabled(props, "env_map_fb_alpha")}
        if name:
            values["envMap"]["texture"] = name
    if enabled(props, "export_reflection"):
        if env:
            values["envMap"].update(reflection(props))
        else:
            values["reflection"] = reflection(props)
    if enabled(props, "export_specular"):
        values["specular"] = {"factor": number(props, "specular_level", .1, positive=True)}
        name = texture(props, "specular_texture")
        if name:
            values["specular"]["texture"] = name
    if dual:
        values["dualTexture"] = {"sourceBlend": integer(props, "dual_src_blend", "5", 11),
                                 "destinationBlend": integer(props, "dual_dst_blend", "6", 11)}
        name = texture(props, "dual_tex")
        if name:
            values["dualTexture"]["texture"] = name
    if bump:
        values["bumpMap"] = {"coefficient": number(props, "bump_map_intensity", 1)}
        name = texture(props, "bump_map_tex")
        if name:
            values["bumpMap"]["texture"] = name
        height = texture(props, "tex_name") if enabled(props, "bump_dif_alpha") else texture(props, "height_map_tex")
        if height:
            values["bumpMap"]["bumpedTexture"] = height
    return values


def mapping(props):
    values = {"surfaceProperties": {key: number(props, key, positive=True)
                                    for key in ("ambient", "diffuse", "specular")}}
    values.update(effects(props))
    if texture(props, "tex_name"):
        values["textureHints"] = {"baseColor": {
            "filterMode": integer(props, "tex_filters", "0", 255),
            "addressU": integer(props, "tex_u_addr", "0", 15),
            "addressV": integer(props, "tex_v_addr", "0", 15)}}
    return values


def imported(material):
    group = getattr(material, "dff", None)
    if group is not None and all(group.is_property_set(key) for key in ("ambient", "diffuse", "specular")):
        return {key: getattr(group, key) for key in FIELDS if hasattr(group, key)}
    props = gtasa_data.as_plain(material.get("dff"))
    return props if isinstance(props, dict) and all(k in props for k in ("ambient", "diffuse", "specular")) else None


def plan(objects):
    materials = set()
    for obj in objects:
        if obj.type != "MESH":
            continue
        if obj.library or obj.override_library or obj.data.library or len(obj.users_scene) > 1:
            raise ValueError(obj.name + ": make the mesh local before converting materials")
        materials.update(asset_users.materials(obj))
    result = {}
    for material in materials:
        props = imported(material)
        if props is None:
            continue
        try:
            values = mapping(props)
        except ValueError as error:
            raise ValueError(material.name + ": " + str(error)) from None
        current = gtasa_data.read(material) or {}
        if "surface" in current or any(key in current for key in values):
            raise ValueError(material.name + ": existing GTA material values are preserved; use a fresh imported material")
        current.update(values)
        result[material] = current
    if not result:
        raise ValueError("select meshes with imported DragonFF surface properties")
    return result


def assign(obj, mesh, slots, materials):
    obj.data = mesh
    for index, link, material in slots:
        if link == "OBJECT" and material in materials:
            obj.material_slots[index].material = materials[material]


def convert(objects):
    objects = [obj for obj in objects if obj.type == "MESH"]
    values = plan(objects)
    materials, meshes = {}, []
    try:
        for material, data in values.items():
            copied = material.copy()
            materials[material] = copied
            gtasa_data.write(copied, data)
        for obj in objects:
            if not (asset_users.materials(obj) & materials.keys()):
                continue
            slots = [(index, slot.link, slot.material) for index, slot in enumerate(obj.material_slots)]
            mesh = obj.data.copy()
            meshes.append((obj, obj.data, mesh, slots))
            for index, material in enumerate(mesh.materials):
                if material in materials:
                    mesh.materials[index] = materials[material]
            for variant in getattr(mesh, "gltf2_variant_mesh_data", ()):
                if variant.material in materials:
                    variant.material = materials[variant.material]
        for obj, _, mesh, slots in meshes:
            assign(obj, mesh, slots, materials)
    except Exception:
        for obj, old, mesh, slots in meshes:
            obj.data = old
            for index, link, material in slots:
                if link == "OBJECT":
                    obj.material_slots[index].material = material
            bpy.data.meshes.remove(mesh)
        for material in materials.values():
            bpy.data.materials.remove(material)
        raise
    return len(materials)


class GTASA_OT_convert_dragonff_materials(bpy.types.Operator):
    """Copy selected meshes' DragonFF material data to Resource System extras"""
    bl_idname = "gtasa.convert_dragonff_materials"
    bl_label = "Convert DragonFF Materials"
    bl_options = {"REGISTER", "UNDO"}

    @classmethod
    def poll(cls, context):
        return context.mode == "OBJECT" and any(obj.type == "MESH" for obj in context.selected_objects)

    def execute(self, context):
        try:
            count = convert(context.selected_objects)
        except Exception as error:
            self.report({"ERROR"}, str(error))
            return {"CANCELLED"}
        self.report({"INFO"}, "converted %d DragonFF materials; check texture names and validate the export" % count)
        return {"FINISHED"}


def register():
    bpy.utils.register_class(GTASA_OT_convert_dragonff_materials)


def unregister():
    bpy.utils.unregister_class(GTASA_OT_convert_dragonff_materials)
