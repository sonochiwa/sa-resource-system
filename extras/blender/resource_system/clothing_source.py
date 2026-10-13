"""Keep unchanged clothing positions and normals at their source precision."""

import hashlib
import json
import math
import struct

from . import glb_file, gtasa_data, ped_parts, shared_faces

CACHE = "_rs_clothing_source"


def fingerprint(obj, field):
    attribute = obj.data.attributes.get("_VERTEX_ID")
    if attribute is None:
        return ""
    values = [value.value for value in attribute.data]
    values.extend(value for row in obj.matrix_world for value in row)
    rig = ped_parts.armature(obj)
    if rig:
        values.extend(value for row in rig.matrix_world for value in row)
        for bone in rig.data.bones:
            values.extend(value for row in bone.matrix_local for value in row)
    vectors = ([vertex.co for vertex in obj.data.vertices] if field == "POSITION"
               else [normal.vector for normal in obj.data.corner_normals])
    values.extend(component for vector in vectors for component in vector)
    return hashlib.sha256(struct.pack("<" + "f" * len(values), *values)).hexdigest()


def source_values(document, binary, mesh):
    result = {"POSITION": {}, "NORMAL": {}}
    for primitive in mesh["primitives"]:
        attributes = primitive["attributes"]
        if "_VERTEX_ID" not in attributes:
            return None
        ids = shared_faces._rows(document, binary, attributes["_VERTEX_ID"])
        if ids is None:
            return None
        ids = [str(int(struct.unpack("<f", row)[0])) for row in ids]
        for field in result:
            if field not in attributes:
                continue
            accessor = document["accessors"][attributes[field]]
            rows = shared_faces._rows(document, binary, attributes[field])
            if rows is None or accessor["componentType"] != 5126 or accessor["type"] != "VEC3":
                return None
            for vertex, row in zip(ids, rows):
                value = list(struct.unpack("<3f", row))
                if not all(math.isfinite(component) for component in value):
                    return None
                if vertex in result[field] and result[field][vertex] != value:
                    return None
                result[field][vertex] = value
    return result


def note(path, scene, meshes_before):
    document, binary = glb_file.read(path)
    shapes = {}
    for node in document.get("nodes", []):
        shape = node.get("extras", {}).get("gtasa", {}).get("bodyShape")
        if shape and "mesh" in node:
            shapes[shape] = source_values(document, binary, document["meshes"][node["mesh"]])
    for obj in ped_parts.parts(scene):
        shape = gtasa_data.get(obj, ("bodyShape",))
        if obj.data.name in meshes_before or not shapes.get(shape):
            continue
        values = shapes[shape]
        signatures = {field: fingerprint(obj, field) for field in values if values[field]}
        obj.data[CACHE] = json.dumps({"values": values, "signatures": signatures}, separators=(",", ":"))


def selected(obj):
    if (CACHE not in obj.data or obj.data.shape_keys or obj.constraints
            or any(modifier.type != "ARMATURE" for modifier in obj.modifiers)):
        return {}
    stored = json.loads(obj.data[CACHE])
    return {field: values for field, values in stored["values"].items()
            if values and stored["signatures"].get(field) == fingerprint(obj, field)}


def restore(document, binary, mesh, values):
    for primitive in mesh["primitives"]:
        attributes = primitive["attributes"]
        if "_VERTEX_ID" not in attributes:
            continue
        ids = shared_faces._rows(document, binary, attributes["_VERTEX_ID"])
        ids = [str(int(struct.unpack("<f", row)[0])) for row in ids]
        for field, source in values.items():
            if field not in attributes or any(vertex not in source for vertex in ids):
                continue
            accessor = document["accessors"][attributes[field]]
            if accessor["componentType"] != 5126 or accessor["type"] != "VEC3":
                raise ValueError("clothing exporter produced an incompatible vector accessor")
            view = document["bufferViews"][accessor["bufferView"]]
            start = view.get("byteOffset", 0) + accessor.get("byteOffset", 0)
            for row, vertex in enumerate(ids):
                offset = start + row * view.get("byteStride", 12)
                binary[offset:offset + 12] = struct.pack("<3f", *source[vertex])
            for key, operation in (("min", min), ("max", max)):
                if key in accessor:
                    accessor[key] = [operation(source[vertex][component] for vertex in ids)
                                     for component in range(3)]
