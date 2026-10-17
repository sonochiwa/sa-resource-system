# Checks the three meshes the CJ clothes builder blends by vertex index.

import math

from . import gtasa_data
from . import ped_parts
from .diagnostics import Results

SHAPES = ("normal", "fat", "ripped")


def shapes(scene):
    return {shape: [obj for obj in ped_parts.parts(scene)
                    if gtasa_data.get(obj, ("bodyShape",)) == shape] for shape in SHAPES}


def _vertex_ids(obj, findings):
    mesh = obj.data
    attribute = mesh.attributes.get("_VERTEX_ID")
    if attribute is None:
        findings.append(("WARNING", obj.name,
                         "no _VERTEX_ID; export can reorder or split vertices differently "
                         "between body shapes; validate the exported GLB"))
        return list(range(len(mesh.vertices)))
    if attribute.domain != "POINT" or attribute.data_type != "FLOAT":
        findings.append(("ERROR", obj.name, "_VERTEX_ID must be a Float attribute on Point"))
        return None
    values = [item.value for item in attribute.data]
    if any(not math.isfinite(value) or value < 0 or value > 65534 or value != int(value)
           for value in values):
        findings.append(("ERROR", obj.name, "_VERTEX_ID needs whole numbers from 0 to 65534"))
        return None
    ids = [int(value) for value in values]
    if not ids or set(ids) != set(range(max(ids) + 1)):
        findings.append(("ERROR", obj.name, "_VERTEX_ID must include every ID from 0 to the largest"))
        return None
    return ids


def _triangles(mesh, ids):
    mesh.calc_loop_triangles()
    triangles = []
    for triangle in mesh.loop_triangles:
        vertices = tuple(ids[index] for index in triangle.vertices)
        # A cyclic rotation keeps winding. GLB validation checks the final order.
        vertices = min(vertices, vertices[1:] + vertices[:1], vertices[2:] + vertices[:2])
        triangles.append((triangle.material_index, vertices))
    return sorted(triangles)


def _skeleton(rig, findings):
    bones = rig.data.bones
    ids = [gtasa_data.get(bone, ("boneId",)) for bone in bones]
    if (not 1 <= len(bones) <= 64 or any(type(value) is not int or value < 0 for value in ids)
            or len(set(ids)) != len(ids)):
        findings.append(("ERROR", rig.name,
                         "clothing needs 1-64 bones with unique non-negative integer boneId values"))
    if sum(bone.parent is None for bone in bones) != 1:
        findings.append(("ERROR", rig.name, "clothing needs one root bone above all other bones"))


def check(scene):
    findings = Results()
    by_shape = shapes(scene)
    for shape, objects in by_shape.items():
        if len(objects) != 1:
            findings.append(("ERROR", scene.name,
                             "clothing needs exactly one skinned mesh with bodyShape " + shape))
    if any(len(objects) != 1 for objects in by_shape.values()):
        return findings
    meshes = [by_shape[shape][0] for shape in SHAPES]
    rig = ped_parts.armature(meshes[0])
    topology = []
    for obj in meshes:
        findings.target = obj
        if not obj.data.uv_layers:
            findings.append(("ERROR", obj.name,
                             "clothing needs a UV map for native body blending; unwrap the mesh"))
        if gtasa_data.get(obj.data, ("normals",)) is False:
            findings.append(("ERROR", obj.name,
                             "clothing normals must be enabled for native body blending"))
        bound = ped_parts.armature(obj)
        if bound is None or bound.type != "ARMATURE" or bound.name not in scene.objects:
            findings.append(("ERROR", obj.name,
                             "clothing needs exactly one Armature modifier with a skeleton in this scene"))
        elif bound != rig:
            findings.append(("ERROR", obj.name, "all body shapes must use the same skeleton"))
        else:
            ped_parts.check_weights(obj, bound, findings)
        ids = _vertex_ids(obj, findings)
        if ids is not None:
            if len(set(ids)) > 65535:
                findings.append(("ERROR", obj.name, "clothing has more than 65535 vertices"))
            topology.append((len(set(ids)), _triangles(obj.data, ids)))
        if any(material and material.use_nodes and any(
                node.type == "TEX_IMAGE" and node.image for node in material.node_tree.nodes)
               for material in obj.data.materials):
            findings.append(("WARNING", obj.name,
                             "clothing materials are untextured in game; textures come from clothes/textures"))
    if rig is not None and rig.type == "ARMATURE":
        findings.target = rig
        _skeleton(rig, findings)
    findings.target = None
    if len(topology) == 3 and any(value != topology[0] for value in topology[1:]):
        findings.append(("ERROR", scene.name,
                         "body shapes differ in vertex IDs, triangles, winding or material assignments"))
    if not any(level == "ERROR" for level, _, _ in findings):
        findings.append(("INFO", scene.name,
                         "three body shapes checked; validate the GLB for exported vertex and primitive order"))
    return findings
