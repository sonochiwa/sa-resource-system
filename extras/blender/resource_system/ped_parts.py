# Checks Blender ped parts before the glTF exporter builds their skins.

import math

import bpy
from mathutils import Matrix

from . import game_view
from . import gtasa_data
from .diagnostics import Results

STOCK_BONE_IDS = frozenset((0, 1, 2, 3, 4, 5, 6, 7, 8, 21, 22, 23, 24, 25, 26,
                            31, 32, 33, 34, 35, 36, 41, 42, 43, 44, 51, 52, 53, 54,
                            201, 301, 302))
MAX_VERTICES = 65535


def export_objects(scene):
    from . import clothing_view
    copies = game_view.copies()
    copies.update(clothing_view.copies())
    # Blender's glTF importer puts bone display shapes in this collection;
    # the exporter always excludes its objects, even when otherwise linked.
    helpers = bpy.data.collections.get("glTF_not_exported")
    return [obj for obj in scene.objects if obj.name not in copies
            and (helpers is None or obj.name not in helpers.objects)]


def parts(scene):
    return [obj for obj in export_objects(scene) if obj.type == "MESH"
            and not any(gtasa_data.has(obj, (key,)) for key in ("collision", "corona", "effect"))]


def armature(obj):
    modifiers = [m for m in obj.modifiers if m.type == "ARMATURE"]
    return modifiers[0].object if len(modifiers) == 1 else None


def export_scene(context, path, options):
    # The exporter follows armature children across scenes. Its collection
    # filter limits those children without changing selection or visibility.
    objects = export_objects(context.scene)
    collection = bpy.data.collections.new("GTA SA ped export")
    context.scene.collection.children.link(collection)
    try:
        for obj in objects:
            collection.objects.link(obj)
        return bpy.ops.export_scene.gltf(filepath=path, collection=collection.name, **options)
    finally:
        bpy.data.collections.remove(collection)


def bone_parent(obj, rig):
    while obj.parent:
        if obj.parent_type == "BONE":
            return obj.parent, obj.parent_bone
        obj = obj.parent
        if obj == rig:
            break
    return None, ""


def check_weights(obj, rig, findings):
    bone_names = {bone.name for bone in rig.data.bones}
    groups = {group.index for group in obj.vertex_groups if group.name in bone_names}
    invalid = sum(any(g.group in groups and (not math.isfinite(g.weight) or g.weight < 0)
                      for g in vertex.groups) for vertex in obj.data.vertices)
    if invalid:
        findings.append(("ERROR", obj.name,
                         "%d vertices have negative or non-finite bone weights" % invalid))
    missing = sum(not any(g.group in groups and g.weight > 0 for g in vertex.groups)
                  for vertex in obj.data.vertices)
    if missing:
        findings.append(("ERROR", obj.name,
                         "%d vertices have no positive weight on the shared skeleton" % missing))


def check(scene):
    findings = Results()
    meshes = parts(scene)
    if not meshes:
        return [("ERROR", scene.name, "a ped needs at least one skinned mesh part")]
    rig = armature(meshes[0])
    settings = gtasa_data.read(meshes[0].data) or {}
    frame = bone_parent(meshes[0], rig)
    identity = Matrix.Identity(4)
    for obj in meshes:
        findings.target = obj
        bound = armature(obj)
        if bound is None or bound.type != "ARMATURE" or bound.name not in scene.objects:
            findings.append(("ERROR", obj.name,
                             "add one Armature modifier bound to the ped skeleton in this scene"))
            continue
        if bound != rig:
            findings.append(("ERROR", obj.name, "all ped parts must use the same armature object"))
        if bone_parent(obj, bound) != frame:
            findings.append(("ERROR", obj.name,
                             "all ped parts must have the same nearest bone parent"))
        data = gtasa_data.read(obj.data) or {}
        if any(data.get(key, True) != settings.get(key, True) for key in ("normals", "lit")):
            findings.append(("ERROR", obj.name,
                             "all ped parts must use matching normals and lit settings"))
        if any(abs(obj.matrix_local[row][col] - identity[row][col]) > 1e-5
               for row in range(4) for col in range(4)):
            findings.append(("WARNING", obj.name,
                             "apply mesh transforms and bind all parts in the same space; "
                             "the loader ignores mesh node transforms"))
        check_weights(obj, bound, findings)
    if rig is not None and rig.type == "ARMATURE":
        findings.target = rig
        if sum(bone.parent is None for bone in rig.data.bones) != 1:
            findings.append(("ERROR", rig.name,
                             "the shared skeleton needs one root bone above all other bones"))
        ids = [gtasa_data.get(bone, ("boneId",)) for bone in rig.data.bones]
        if (len(ids) != 32 or any(type(value) is not int for value in ids)
                or set(ids) != STOCK_BONE_IDS):
            findings.append(("ERROR", rig.name,
                             "the shared skeleton needs exactly the 32 stock boneId values"))
    findings.target = None
    vertices = sum(len(obj.data.vertices) for obj in meshes)
    if vertices > MAX_VERTICES:
        findings.append(("ERROR", scene.name,
                         "%d vertices across ped parts; the limit is 65535" % vertices))
    else:
        findings.append(("INFO", scene.name,
                         "%d ped parts, %d Blender vertices; UV and normal seams can add "
                         "vertices on export, so validate the combined limit" % (len(meshes), vertices)))
    return findings
