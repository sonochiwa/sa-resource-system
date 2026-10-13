"""Carry every positive Blender bone weight through the glTF exporter."""

from contextlib import contextmanager
import struct

import bpy

from . import clothing_source, glb_file, gtasa_data, image_scope, ped_parts, shared_faces

OWNER = "_rs_weight_owner"
JOINTS = tuple("_RS_JOINT" + str(i) for i in range(4))
WEIGHTS = tuple("_RS_WEIGHT" + str(i) for i in range(4))


def rows(obj, rig):
    bones = {bone.name: index for index, bone in enumerate(rig.data.bones)}
    groups = {group.index: bones[group.name] for group in obj.vertex_groups if group.name in bones}
    result = []
    for vertex in obj.data.vertices:
        values = [(groups[g.group], g.weight) for g in vertex.groups
                  if g.group in groups and g.weight > 0]
        values.sort(key=lambda value: value[1], reverse=True)
        if not 1 <= len(values) <= 4:
            raise ValueError(obj.name + ": vertices need one to four positive bone weights")
        result.append(values + [(0, 0.0)] * (4 - len(values)))
    return result


@contextmanager
def staged(scene):
    copies, owners = [], {}
    try:
        for obj in ped_parts.parts(scene):
            rig = ped_parts.armature(obj)
            if rig is None:
                continue
            if OWNER in obj.data or any(name in obj.data.attributes for name in JOINTS + WEIGHTS):
                raise ValueError(obj.name + ": reserved skin export attributes already exist")
            values = rows(obj, rig)
            mesh = obj.data.copy()
            copies.append((obj, obj.data, mesh))
            owner = len(owners)
            owners[owner] = {"bones": [gtasa_data.get(bone, ("boneId",)) for bone in rig.data.bones],
                             "source": clothing_source.selected(obj)}
            if clothing_source.CACHE in mesh:
                del mesh[clothing_source.CACHE]
            mesh[OWNER] = owner
            for component in range(4):
                for name, column in ((JOINTS[component], 0), (WEIGHTS[component], 1)):
                    attribute = mesh.attributes.new(name, "FLOAT", "POINT")
                    attribute.data.foreach_set("value", [row[component][column] for row in values])
            obj.data = mesh
            for vertex in mesh.vertices:
                for group in vertex.groups:
                    if 0 < group.weight <= 0.0001:
                        obj.vertex_groups[group.group].add([vertex.index], 0.001, "REPLACE")
        yield owners
    finally:
        for obj, original, mesh in copies:
            obj.data = original
            bpy.data.meshes.remove(mesh)


def scalar(document, binary, index):
    accessor = document["accessors"][index]
    if accessor["type"] != "SCALAR" or accessor["componentType"] != 5126:
        raise ValueError("skin export attribute is not a float scalar")
    return [struct.unpack("<f", row)[0] for row in shared_faces._rows(document, binary, index)]


def overwrite(document, binary, index, values):
    accessor = document["accessors"][index]
    formats = {5121: "B", 5123: "H", 5126: "f"}
    code = formats[accessor["componentType"]]
    if accessor["type"] != "VEC4" or accessor["count"] != len(values) or accessor.get("normalized"):
        raise ValueError("skin exporter produced an incompatible accessor")
    view = document["bufferViews"][accessor["bufferView"]]
    start = view.get("byteOffset", 0) + accessor.get("byteOffset", 0)
    size = struct.calcsize("<" + code * 4)
    for row, value in enumerate(values):
        offset = start + row * view.get("byteStride", size)
        binary[offset:offset + size] = struct.pack("<" + code * 4, *value)


def compact(document, binary, dropped):
    accessors = document["accessors"]
    views = {accessors[index]["bufferView"] for index in dropped}
    remap = {old: new for new, old in enumerate(i for i in range(len(accessors)) if i not in dropped)}
    for mesh in document.get("meshes", []):
        for primitive in mesh["primitives"]:
            for attributes in [primitive["attributes"], *primitive.get("targets", [])]:
                for key, index in attributes.items():
                    attributes[key] = remap[index]
            if "indices" in primitive:
                primitive["indices"] = remap[primitive["indices"]]
    for skin in document.get("skins", []):
        if "inverseBindMatrices" in skin:
            skin["inverseBindMatrices"] = remap[skin["inverseBindMatrices"]]
    for animation in document.get("animations", []):
        for sampler in animation["samplers"]:
            for key in ("input", "output"):
                sampler[key] = remap[sampler[key]]
    document["accessors"] = [value for i, value in enumerate(accessors) if i not in dropped]
    views.difference_update(image_scope.referenced_views(document))
    return glb_file._drop_views(document, binary, views) if views else bytes(binary)


def restore(path, owners):
    document, binary = glb_file.read(path)
    binary = bytearray(binary)
    dropped = set()
    for node in document.get("nodes", []):
        if "mesh" not in node or "skin" not in node:
            continue
        mesh = document["meshes"][node["mesh"]]
        owner = mesh.get("extras", {}).get(OWNER)
        if owner is None:
            continue
        bone_ids = owners[owner]["bones"]
        joints = document["skins"][node["skin"]]["joints"]
        joint_map = {gtasa_data.as_plain(document["nodes"][joint].get("extras", {}).get("gtasa", {})).get("boneId"): index
                     for index, joint in enumerate(joints)}
        for primitive in mesh["primitives"]:
            attributes = primitive["attributes"]
            weights = list(zip(*(scalar(document, binary, attributes[name]) for name in WEIGHTS)))
            source = list(zip(*(scalar(document, binary, attributes[name]) for name in JOINTS)))
            mapped = [[joint_map[bone_ids[int(joint)]] if weight else 0
                       for joint, weight in zip(row, influence)] for row, influence in zip(source, weights)]
            overwrite(document, binary, attributes["JOINTS_0"], mapped)
            overwrite(document, binary, attributes["WEIGHTS_0"], weights)
            for name in JOINTS + WEIGHTS:
                dropped.add(attributes.pop(name))
        del mesh["extras"][OWNER]
        clothing_source.restore(document, binary, mesh, owners[owner]["source"])
    if dropped:
        binary = compact(document, binary, dropped)
        glb_file.write(path, document, binary)
