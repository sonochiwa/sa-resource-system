"""Transfer representable corner normal edits into source vertex streams."""

import struct

import numpy as np


def changes(obj, record, document, current):
    previous = record["normals"]
    if current == previous:
        return {}
    if (previous["custom"] is None or current["custom"] is None or
            current["smooth"] != previous["smooth"] or
            current["sharp"] != previous["sharp"] or
            len(current["custom"]) != len(previous["custom"]) or
            len(current["custom"]) != len(obj.data.loops) or
            len(obj.data.corner_normals) != len(obj.data.loops)):
        return None
    nodes = [node for node in document["nodes"] if node.get("mesh") is not None
             and not any(key in node.get("extras", {}).get("gtasa", {})
                         for key in ("collision", "corona", "effect"))]
    if len(nodes) != 1:
        return None
    primitives = document["meshes"][nodes[0]["mesh"]]["primitives"]
    accessors = {primitive["attributes"].get("NORMAL") for primitive in primitives}
    if len(accessors) != 1 or None in accessors:
        return None
    index = next(iter(accessors))
    accessor = document["accessors"][index]
    if (accessor["componentType"] != 5126 or accessor["type"] != "VEC3" or
            "bufferView" not in accessor or "sparse" in accessor or
            accessor["count"] != document["accessors"][record["accessor"]]["count"]):
        return None
    identities = record.get("vertices", list(range(len(record["positions"]))))
    edits, states = {}, {}
    for loop, normal, before, after in zip(obj.data.loops, obj.data.corner_normals,
                                           previous["custom"], current["custom"]):
        vertex = loop.vertex_index
        origin = identities[vertex]
        changed = before != after
        if origin in states and states[origin] != changed:
            return None
        states[origin] = changed
        if not changed:
            continue
        vector = np.asarray(record["inverse"][vertex]) @ np.asarray(normal.vector)
        length = np.linalg.norm(vector)
        if not np.isfinite(vector).all() or not np.isfinite(length) or length == 0:
            raise ValueError("Model normal edit contains a zero or non-finite direction")
        vector = vector / length
        if origin in edits and not np.array_equal(edits[origin], vector):
            return None
        edits[origin] = vector
    return {"accessor": index, "values": {vertex: [value[0], value[2], -value[1]]
                                         for vertex, value in edits.items()}}


def set_custom(obj, rows):
    for item, value in zip(obj.data.attributes["custom_normal"].data, rows):
        item.value = value
    obj.data.update()


def write(document, binary, changes):
    if not changes:
        return
    accessor = document["accessors"][changes["accessor"]]
    view = document["bufferViews"][accessor["bufferView"]]
    start = view.get("byteOffset", 0) + accessor.get("byteOffset", 0)
    stride = view.get("byteStride", 12)
    for vertex, value in changes["values"].items():
        struct.pack_into("<3f", binary, start + vertex * stride, *value)
    if "min" in accessor or "max" in accessor:
        rows = [struct.unpack_from("<3f", binary, start + vertex * stride)
                for vertex in range(accessor["count"])]
        for key, bound in (("min", min), ("max", max)):
            if key in accessor:
                accessor[key] = [bound(row[axis] for row in rows) for axis in range(3)]
