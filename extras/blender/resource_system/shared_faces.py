# Blender keeps one face per set of vertices, so the second face of a
# double-sided pair that shares its vertices would be lost on import. Format
# glbs keep the game's vertices as stored (format.md 5.5), pairs included;
# before the import, a copy of the file gives every face that repeats the
# vertices of an earlier face of its mesh vertices of its own, copies of the
# shared ones, and writes strips and fans as triangle lists.

import json
import os
import struct
import urllib.parse

from . import glb_file

COMPONENT_SIZES = {5120: 1, 5121: 1, 5122: 2, 5123: 2, 5125: 4, 5126: 4}
TYPE_COUNTS = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4, "MAT2": 4, "MAT3": 9, "MAT4": 16}
INDEX_FORMATS = {5121: "B", 5123: "H", 5125: "I"}
TRIANGLES = 4
TRIANGLE_STRIP = 5
TRIANGLE_FAN = 6
UNSIGNED_SHORT = 5123
UNSIGNED_INT = 5125


def _rows(document, binary, index):
    """The elements of an accessor as bytes, or None for one without a buffer
    view or with sparse values."""
    accessor = document["accessors"][index]
    if "bufferView" not in accessor or "sparse" in accessor:
        return None
    size = COMPONENT_SIZES[accessor["componentType"]] * TYPE_COUNTS[accessor["type"]]
    view = document["bufferViews"][accessor["bufferView"]]
    stride = view.get("byteStride") or size
    data = glb_file.view_bytes(document, binary, accessor["bufferView"])
    start = accessor.get("byteOffset", 0)
    return [bytes(data[start + i * stride:start + i * stride + size])
            for i in range(accessor["count"])]


def _indices(document, binary, primitive, count):
    if "indices" not in primitive:
        return list(range(count))
    accessor = document["accessors"][primitive["indices"]]
    rows = _rows(document, binary, primitive["indices"])
    if rows is None:
        return None
    unpack = "<" + INDEX_FORMATS[accessor["componentType"]]
    return [struct.unpack(unpack, row)[0] for row in rows]


def _triangles(mode, indices):
    """The triangles of a primitive in glTF's corner order; the degenerate
    joints of a strip are left out."""
    if mode == TRIANGLES:
        return [tuple(indices[i:i + 3]) for i in range(0, len(indices) - 2, 3)]
    if mode == TRIANGLE_FAN:
        return [(indices[0], indices[i], indices[i + 1]) for i in range(1, len(indices) - 1)]
    triangles = []
    for i in range(len(indices) - 2):
        odd = i % 2
        triangle = (indices[i], indices[i + 1 + odd], indices[i + 2 - odd])
        if len(set(triangle)) == 3:
            triangles.append(triangle)
    return triangles


def _add_accessor(document, binary, source, rows):
    """Appends the rows as a copy of accessor `source` with its own view."""
    binary += b"\0" * (-len(binary) % 4)
    views = document["bufferViews"]
    views.append({"buffer": 0, "byteOffset": len(binary), "byteLength": len(b"".join(rows))})
    binary += b"".join(rows)
    accessor = {key: value for key, value in source.items()
                if key not in ("bufferView", "byteOffset", "sparse")}
    accessor.update({"bufferView": len(views) - 1, "count": len(rows)})
    document["accessors"].append(accessor)
    return len(document["accessors"]) - 1


def _add_indices(document, binary, triangles, vertices):
    component = UNSIGNED_SHORT if vertices < 0xFFFF else UNSIGNED_INT
    flat = [index for triangle in triangles for index in triangle]
    rows = [struct.pack("<" + INDEX_FORMATS[component], index) for index in flat]
    template = {"componentType": component, "type": "SCALAR"}
    return _add_accessor(document, binary, template, rows)


def _split_group(document, binary, primitives, mappings=None):
    """Rewrites primitives that share their attribute accessors. Returns the
    number of faces given vertices of their own, or None when nothing
    changes."""
    attributes = primitives[0]["attributes"]
    rows = {name: _rows(document, binary, index) for name, index in attributes.items()}
    if any(value is None for value in rows.values()):
        return None
    count = len(rows["POSITION"])
    seen = set()
    copies = []
    faces = []
    for primitive in primitives:
        indices = _indices(document, binary, primitive, count)
        if indices is None:
            return None
        triangles = []
        for triangle in _triangles(primitive.get("mode", TRIANGLES), indices):
            key = tuple(sorted(triangle))
            if key in seen:
                copied = tuple(count + len(copies) + corner for corner in range(3))
                copies.extend(triangle)
                triangle = copied
            seen.add(key)
            triangles.append(triangle)
        faces.append(triangles)
    if not copies and all(p.get("mode", TRIANGLES) == TRIANGLES for p in primitives):
        return None
    new_attributes = {}
    for name, index in attributes.items():
        extended = rows[name] + [rows[name][vertex] for vertex in copies]
        new_attributes[name] = _add_accessor(document, binary,
                                             document["accessors"][index], extended)
    if mappings is not None:
        origin = mappings[attributes["POSITION"]]
        mappings[new_attributes["POSITION"]] = {
            "accessor": origin["accessor"],
            "vertices": origin["vertices"] + [origin["vertices"][i] for i in copies]}
    for primitive, triangles in zip(primitives, faces):
        primitive["attributes"] = dict(new_attributes)
        primitive["indices"] = _add_indices(document, binary, triangles, count + len(copies))
        primitive["mode"] = TRIANGLES
    return len(copies) // 3


def prepare_import(source, target, mappings=None):
    """Writes `target`, a copy of the glb at `source` ready for Blender's
    importer, when a face needs vertices of its own or a primitive is a strip
    or a fan; its image uris then name the files next to `source`. Returns
    the number of faces given vertices of their own, or None when the file
    imports as it is."""
    document, binary = glb_file.read(source)
    if mappings is not None:
        for mesh in document.get("meshes", []):
            for primitive in mesh.get("primitives", []):
                index = primitive.get("attributes", {}).get("POSITION")
                if index is not None:
                    mappings[index] = {"accessor": index,
                                       "vertices": list(range(document["accessors"][index]["count"]))}
    binary = bytearray(binary)
    # JSON's integer spelling -0 loses its sign in Blender's decoder.
    # Staging writes it as -0.0, keeping the original file unchanged.
    changed = glb_file.has_negative_zero(document)
    faces = 0
    for mesh in document.get("meshes", []):
        groups = {}
        for primitive in mesh.get("primitives", []):
            mode = primitive.get("mode", TRIANGLES)
            if mode in (TRIANGLES, TRIANGLE_STRIP, TRIANGLE_FAN) and \
                    "POSITION" in primitive.get("attributes", {}):
                key = json.dumps(primitive["attributes"], sort_keys=True)
                groups.setdefault(key, []).append(primitive)
        for primitives in groups.values():
            split = _split_group(document, binary, primitives, mappings)
            if split is not None:
                changed = True
                faces += split
    if not changed:
        return None
    folder = os.path.dirname(os.path.abspath(source))
    for image in document.get("images", []):
        uri = image.get("uri")
        if uri and not uri.startswith("data:"):
            path = os.path.normpath(os.path.join(folder, urllib.parse.unquote(uri)))
            image["uri"] = urllib.parse.quote(path.replace("\\", "/"), safe="/:")
    if document.get("buffers"):
        document["buffers"][0]["byteLength"] = len(binary)
    glb_file.write(target, document, bytes(binary))
    return faces
