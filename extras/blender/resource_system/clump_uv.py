"""Transfer consistent corner UV edits without rebuilding source skin data."""

from contextlib import contextmanager
import struct

import numpy as np


def snapshot(obj):
    layers = getattr(obj.data, "uv_layers", None)
    if layers is None or len(layers) != 1 or layers.active is None:
        return None
    return {"name": layers.active.name, "values": [list(item.uv) for item in layers.active.data]}


def changes(obj, record, document):
    before = record.get("uv")
    if before is None:
        return {}
    after = snapshot(obj)
    if after == before:
        return {}
    if (after is None or before["name"] != after["name"] or
            len(before["values"]) != len(after["values"]) or
            len(after["values"]) != len(obj.data.loops)):
        return None
    indices = {primitive["attributes"].get("TEXCOORD_0") for mesh in document.get("meshes", [])
               for primitive in mesh["primitives"] if "JOINTS_0" in primitive["attributes"]}
    if len(indices) != 1 or None in indices:
        return None
    index = next(iter(indices))
    accessor = document["accessors"][index]
    if (accessor["componentType"] != 5126 or accessor["type"] != "VEC2" or
            "bufferView" not in accessor or "sparse" in accessor or accessor.get("normalized") or
            accessor["count"] != document["accessors"][record["accessor"]]["count"]):
        return None
    values, edited = {}, set()
    for loop, old, new in zip(obj.data.loops, before["values"], after["values"]):
        if not np.isfinite(new).all():
            raise ValueError("Model UV edit contains a non-finite value")
        origin = record["vertices"][loop.vertex_index]
        if origin in values and values[origin] != new:
            return None
        values[origin] = new
        if old != new:
            edited.add(origin)
    return {"accessor": index, "values": {origin: [values[origin][0], 1 - values[origin][1]]
                                         for origin in edited}} if edited else {}


@contextmanager
def baseline(obj, record, edits):
    if not edits:
        yield
        return
    layer = obj.data.uv_layers.active
    current = [tuple(item.uv) for item in layer.data]
    try:
        for item, value in zip(layer.data, record["uv"]["values"]):
            item.uv = value
        yield
    finally:
        for item, value in zip(layer.data, current):
            item.uv = value


def write(document, binary, edits):
    if not edits:
        return
    accessor = document["accessors"][edits["accessor"]]
    view = document["bufferViews"][accessor["bufferView"]]
    start = view.get("byteOffset", 0) + accessor.get("byteOffset", 0)
    stride = view.get("byteStride", 8)
    for index, value in edits["values"].items():
        struct.pack_into("<2f", binary, start + index * stride, *value)
    for key, bound in (("min", min), ("max", max)):
        if key in accessor:
            rows = [struct.unpack_from("<2f", binary, start + i * stride) for i in range(accessor["count"])]
            accessor[key] = [bound(row[axis] for row in rows) for axis in range(2)]
