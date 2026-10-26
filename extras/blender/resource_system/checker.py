# Checks the scene for what Blender or the exporter would lose or change
# before a glb is written. Each finding is (level, subject, message), level
# "ERROR" or "WARNING".

import math

import bpy

from . import asset_users
from . import gtasa_data
from . import clothing
from . import ped_parts
from . import schema
from . import scene_report

MAX_FRAME_NAME = 23
MAX_TEXTURE_NAME = 31
MAX_UV_SETS = 8
MAX_INFLUENCES = 4
NIGHT_COLOUR = "_NIGHT_COLOR"


def _shared_vertex_sets(mesh):
    """Faces whose vertex set equals another face's, and faces that repeat a
    vertex; Blender's importer and mesh validation drop both."""
    seen = set()
    duplicates = repeated = 0
    for polygon in mesh.polygons:
        vertices = tuple(polygon.vertices)
        key = frozenset(vertices)
        if len(key) < len(vertices):
            repeated += 1
        elif key in seen:
            duplicates += 1
        seen.add(key)
    return duplicates, repeated


def _check_colours(obj, mesh, findings):
    attributes = mesh.color_attributes
    for attribute in attributes:
        if attribute.data_type == "BYTE_COLOR":
            findings.append(("WARNING", obj.name,
                             "colour attribute %s is 8-bit (Byte Color): Blender stores it as "
                             "sRGB bytes, so linear values drift; convert it to Color (float)"
                             % attribute.name))
    active = attributes.active_color
    names = [a.name for a in attributes]
    if active is not None and active.name == NIGHT_COLOUR and len(names) > 1:
        findings.append(("ERROR", obj.name,
                         "the active colour attribute is _NIGHT_COLOR, so the day colours "
                         "would be exported from it; make the day attribute active"))


def _check_mesh(obj, findings):
    mesh = obj.data
    invalid = next((vertex.index for vertex in mesh.vertices
                    if any(not math.isfinite(value) for value in vertex.co)), None)
    if invalid is not None:
        findings.append(("ERROR", obj.name, "vertex %d has non-finite coordinates" % invalid))
    duplicates, repeated = _shared_vertex_sets(mesh)
    if duplicates or repeated:
        findings.append(("WARNING", obj.name,
                         "%d faces reuse another face's vertices, which only the add-on's "
                         "import keeps, and %d repeat a vertex, which no import keeps"
                         % (duplicates, repeated)))
    _check_colours(obj, mesh, findings)
    if len(mesh.uv_layers) > MAX_UV_SETS:
        findings.append(("WARNING", obj.name, "%d UV maps; a geometry holds eight"
                         % len(mesh.uv_layers)))
    if mesh.shape_keys:
        findings.append(("WARNING", obj.name, "shape keys are ignored by the loader"))
    modifiers = [m.name for m in obj.modifiers if m.type != "ARMATURE"]
    if modifiers:
        findings.append(("WARNING", obj.name,
                         "modifiers are not applied on export: " + ", ".join(modifiers)))
    if obj.vertex_groups and any(
            sum(1 for g in v.groups if g.weight > 0) > MAX_INFLUENCES for v in mesh.vertices):
        findings.append(("WARNING", obj.name, "vertices with more than 4 bone weights; the "
                         "export keeps the 4 largest (Weights > Limit Total)"))


def _check_values(owner_kind, datablock, subject, findings, asset_types=()):
    """Unknown keys and enum values of a gtasa object. The root's also holds
    the asset data of its type (asset_types: the type, or every type while
    it is not known); an unknown key of a known type is an error, as validate
    reports it (format.md 6)."""
    data = gtasa_data.read(datablock)
    if data is None:
        return
    if owner_kind == "material":
        from . import uv_editor
        animations = data.get("uvAnimations", [])
        for index, entry in enumerate(animations if isinstance(animations, list) else []):
            error = uv_editor.playback_error(entry) if isinstance(entry, dict) else "expected an object"
            if error:
                findings.append(("ERROR", subject, "UV animation #%d: %s" % (index, error)))
    known = dict(schema.properties(gtasa_data.definition(owner_kind)))
    for asset_type in asset_types:
        known.update(schema.asset_definition(asset_type)["properties"])
    level = "ERROR" if len(asset_types) == 1 else "WARNING"
    for key in schema.unknown_keys({"properties": known}, data):
        findings.append((level, subject, "unknown key %s in gtasa (ignored)" % key))
    for key, value in data.items():
        rule = known.get(key)
        allowed = schema.enum_values(rule) if rule else None
        if allowed is not None and value not in allowed:
            findings.append(("ERROR", subject, "%s %r is not one of %s"
                             % (key, value, ", ".join(map(str, allowed[:12])))))


def _part_materials(objects):
    materials = set()
    for obj in objects:
        if obj.type != "MESH":
            continue
        materials.update(asset_users.materials(obj))
    return sorted(materials, key=lambda material: material.name)


def _check_images(objects, materials, scoped, findings):
    image_users = {}
    for material in materials:
        for image in asset_users.images(material):
            image_users.setdefault(image, set()).update(asset_users.users(objects, material))
    images = image_users if scoped else bpy.data.images
    for image in images:
        if image.users and len(image.name) > MAX_TEXTURE_NAME and image.type in ("IMAGE", "UV_TEST"):
            findings.append(scene_report.Finding("WARNING", image.name,
                             "texture names hold 31 characters; the loader leaves this image out",
                             image_users.get(image, ())))


def check_scene(scene):
    findings = []
    objects = ped_parts.export_objects(scene)
    roots = [o.name for o in objects if gtasa_data.get(o, ("role",)) == "root"]
    if not roots:
        findings.append(("ERROR", scene.name, "no object has role root, so the glb carries no "
                         "asset data and the game does not load it"))
    elif len(roots) > 1:
        findings.append(("ERROR", scene.name, "several objects have role root: " +
                         ", ".join(roots)))
    asset_types = schema.ASSET_TYPES
    category = bpy.context.window_manager.gtasa_category
    if category == "NONE":
        findings.append(("WARNING", scene.name, "no category folder is set (Asset panel), so "
                         "the root's asset data is not checked"))
    elif roots:
        asset_types = (schema.asset_type(category,
                                         gtasa_data.read(scene.objects[roots[0]]) or {}),)
    findings = scene_report.owned(findings, ())
    if asset_types == ("ped",):
        findings.extend(ped_parts.check(scene))
    elif asset_types == ("clothing",):
        findings.extend(clothing.check(scene))
    for obj in objects:
        local = []
        _check_values("object", obj, obj.name, local,
                      asset_types if obj.name in roots[:1] else ())
        findings.extend(scene_report.owned(local, [obj]))
        data = gtasa_data.read(obj)
        name = obj.name.rsplit(".", 1)[0] if obj.name[-4:-3] == "." else obj.name
        data_node = data is not None and any(k in data for k in ("collision", "corona", "effect"))
        if not data_node and "role" not in (data or {}) and len(name) > MAX_FRAME_NAME:
            findings.append(scene_report.Finding("WARNING", obj.name, "frame names hold 23 characters; vehicles, "
                             "weapons, animated objects and clumps with a longer one are "
                             "rejected", [obj]))
        if obj.type == "MESH":
            local = []
            _check_mesh(obj, local)
            findings.extend(scene_report.owned(local, [obj]))
            local = []
            _check_values("mesh", obj.data, obj.data.name, local)
            findings.extend(scene_report.owned(local, asset_users.users(objects, obj.data)))
    materials = _part_materials(objects)
    for material in materials:
        if material.users:
            local = []
            _check_values("material", material, material.name, local)
            findings.extend(scene_report.owned(local, asset_users.users(objects, material)))
    _check_images(objects, materials, True, findings)
    return findings


class GTASA_OT_check_scene(bpy.types.Operator):
    """Check the scene for data Blender or the exporter would lose"""
    bl_idname = "gtasa.check_scene"
    bl_label = "Check Scene"

    def execute(self, context):
        findings = check_scene(context.scene)
        scene_report.update(context, findings)
        for level, subject, message in findings:
            self.report({level}, subject + ": " + message)
        if not findings:
            self.report({"INFO"}, "no problems found")
        return {"FINISHED"}


def register():
    bpy.utils.register_class(GTASA_OT_check_scene)


def unregister():
    bpy.utils.unregister_class(GTASA_OT_check_scene)
