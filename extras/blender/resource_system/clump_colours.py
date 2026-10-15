"""Transfer agreeing day-colour edits without rebuilding model streams."""

from contextlib import contextmanager
import struct

import numpy as np


def snapshot(obj):
    layers = getattr(obj.data, "color_attributes", None)
    if layers is None:
        return {"active": None, "render": None, "layers": []}
    return {"active": layers.active_color.name if layers.active_color else None,
            "render": layers[layers.render_color_index].name if len(layers) else None,
            "layers": [{"name": layer.name, "domain": layer.domain,
                        "type": layer.data_type,
                        "values": [list(item.color) for item in layer.data]}
                       for layer in layers]}


def storage(document, accessor):
    if "bufferView" not in accessor:
        return None
    view = document["bufferViews"][accessor["bufferView"]]
    component = {5120: 1, 5121: 1, 5122: 2, 5123: 2, 5125: 4, 5126: 4}[accessor["componentType"]]
    kind = accessor["type"]
    if kind.startswith("MAT"):
        side = int(kind[-1])
        width = ((side * component + 3) // 4) * 4 * side
    else:
        width = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}[kind] * component
    return (view.get("buffer", 0), view.get("byteOffset", 0) + accessor.get("byteOffset", 0),
            view.get("byteStride", width), width, accessor["count"])


def isolated(document, index):
    target = storage(document, document["accessors"][index])
    buffer, start, stride, width, count = target
    if buffer != 0 or stride < width:
        return False
    for other_index, accessor in enumerate(document["accessors"]):
        if other_index == index:
            continue
        if "sparse" in accessor:
            return False
        other = storage(document, accessor)
        if other is None or other[0] != buffer or not other[4] or not count:
            continue
        _, origin, step, size, rows = other
        if step < size:
            return False
        if start + (count - 1) * stride + width <= origin or origin + (rows - 1) * step + size <= start:
            continue
        for row in range(count):
            first = start + row * stride
            low = max(0, (first - origin - size) // step + 1)
            high = min(rows - 1, (first + width - 1 - origin) // step)
            if low <= high:
                return False
    return True


def changes(obj, record, document):
    before = record.get("colours")
    if before is None:
        return {}
    after = snapshot(obj)
    if before == after:
        return {}
    if ({k: v for k, v in before.items() if k != "layers"} !=
            {k: v for k, v in after.items() if k != "layers"} or
            len(before["layers"]) != len(after["layers"])):
        return None
    edited = [(old, new) for old, new in zip(before["layers"], after["layers"]) if old != new]
    if len(edited) != 1:
        return None
    old, new = edited[0]
    if (new["name"] != "Color" or new["type"] != "FLOAT_COLOR" or
            {k: v for k, v in old.items() if k != "values"} !=
            {k: v for k, v in new.items() if k != "values"} or
            len(old["values"]) != len(new["values"])):
        return None
    primitives = [p for mesh in document.get("meshes", []) for p in mesh["primitives"]
                  if p["attributes"].get("POSITION") == record["accessor"]]
    indices = {p["attributes"].get("COLOR_0") for p in primitives}
    if len(indices) != 1 or None in indices:
        return None
    index = next(iter(indices))
    for mesh in document.get("meshes", []):
        for primitive in mesh["primitives"]:
            attributes = primitive["attributes"]
            if any(value == index and (name != "COLOR_0" or attributes.get("POSITION") !=
                                       record["accessor"]) for name, value in attributes.items()):
                return None
    accessor = document["accessors"][index]
    if (accessor["type"] not in ("VEC3", "VEC4") or "sparse" in accessor or
            "bufferView" not in accessor or accessor["count"] !=
            document["accessors"][record["accessor"]]["count"] or
            (accessor["componentType"], bool(accessor.get("normalized"))) not in
            ((5126, False), (5123, True))):
        return None
    if not isolated(document, index):
        return None
    points = ([loop.vertex_index for loop in obj.data.loops] if new["domain"] == "CORNER"
              else list(range(len(obj.data.vertices))) if new["domain"] == "POINT" else [])
    if len(points) != len(new["values"]):
        return None
    values, changed = {}, set()
    for point, previous, value in zip(points, old["values"], new["values"]):
        if not np.isfinite(value).all() or any(v < 0 or v > 1 for v in value):
            raise ValueError("Model colour edit must contain finite values from zero to one")
        origin = record["vertices"][point]
        if (origin in values and values[origin] != value or
                accessor["type"] == "VEC3" and value[3] != 1):
            return None
        values[origin] = value
        if previous != value:
            changed.add(origin)
    return {"accessor": index, "values": {i: values[i] for i in changed}} if changed else {}


@contextmanager
def baseline(obj, record, edits):
    if not edits:
        yield
        return
    layer = obj.data.color_attributes["Color"]
    current = [tuple(item.color) for item in layer.data]
    original = next(item for item in record["colours"]["layers"] if item["name"] == "Color")
    try:
        for item, value in zip(layer.data, original["values"]):
            item.color = value
        yield
    finally:
        for item, value in zip(layer.data, current):
            item.color = value


def write(document, binary, edits):
    if not edits:
        return
    accessor = document["accessors"][edits["accessor"]]
    view = document["bufferViews"][accessor["bufferView"]]
    width = 3 if accessor["type"] == "VEC3" else 4
    normalized = accessor["componentType"] == 5123
    code = "<%d%s" % (width, "H" if normalized else "f")
    stride = view.get("byteStride", struct.calcsize(code))
    start = view.get("byteOffset", 0) + accessor.get("byteOffset", 0)
    for index, value in edits["values"].items():
        value = value[:width]
        if normalized:
            value = [round(v * 65535) for v in value]
        struct.pack_into(code, binary, start + index * stride, *value)
    for key, bound in (("min", min), ("max", max)):
        if key in accessor:
            rows = [struct.unpack_from(code, binary, start + i * stride)
                    for i in range(accessor["count"])]
            accessor[key] = [bound(row[axis] for row in rows) for axis in range(width)]
