"""Keep checked position edits in models with several rigid mesh parts."""

import hashlib
import json
import math
import os
from pathlib import Path
import struct
import tempfile

from . import clump_positions
from . import glb_file
from . import ped_parts
from . import shared_faces
from . import vertex_identity


def source_points(document, binary, node):
    if "skin" in node:
        return None
    points = {}
    for primitive in document["meshes"][node["mesh"]]["primitives"]:
        index = primitive.get("attributes", {}).get("POSITION")
        mode = primitive.get("mode", 4)
        if index is None or mode not in (4, 5, 6):
            return None
        accessor = document["accessors"][index]
        if (accessor["componentType"] != 5126 or accessor["type"] != "VEC3"
                or "sparse" in accessor):
            return None
        rows = shared_faces._rows(document, binary, index)
        indices = shared_faces._indices(document, binary, primitive, accessor["count"])
        if rows is None or indices is None:
            return None
        used = {vertex for face in shared_faces._triangles(mode, indices) for vertex in face}
        for vertex in used:
            x, y, z = struct.unpack("<3f", rows[vertex])
            if not all(math.isfinite(value) for value in (x, y, z)):
                return None
            points.setdefault((x, -z, y), set()).add((index, vertex))
    return points


def record(obj, points):
    if obj.modifiers or obj.constraints or obj.data.shape_keys:
        return None
    positions = [list(vertex.co) for vertex in obj.data.vertices]
    if not positions or set(points) != {tuple(row) for row in positions}:
        return None
    return {"owner": obj.name, "positions": positions,
            "targets": [sorted(points[tuple(row)]) for row in positions],
            "normals": clump_positions.normal_state(obj)}


def note(scene, document, binary):
    owners = ped_parts.parts(scene)
    nodes = clump_positions.model_nodes(document)
    if len(owners) < 2 or len(nodes) != len(owners):
        return None
    records, used, objects = [], set(), []
    for node in nodes:
        name = node.get("name")
        points = source_points(document, binary, node)
        if not name or points is None:
            return None
        matches = []
        for obj in owners:
            suffix = obj.name[len(name):] if obj.name.startswith(name) else "?"
            if obj.name not in used and (not suffix or
                    (suffix.startswith(".") and suffix[1:].isdigit())):
                saved = record(obj, points)
                if saved is not None:
                    matches.append((obj, saved))
        if len(matches) != 1:
            return None
        obj, saved = matches[0]
        if vertex_identity.NAME in obj.data.attributes:
            return None
        primitives = document["meshes"][node["mesh"]]["primitives"]
        saved["has_normals"] = any("NORMAL" in p["attributes"] for p in primitives)
        records.append(saved)
        objects.append(obj)
        used.add(obj.name)
    captured = set()
    for obj, saved in zip(objects, records):
        if obj.data.as_pointer() not in captured:
            vertex_identity.capture(obj, saved)
            captured.add(obj.data.as_pointer())
        else:
            saved["identity"] = vertex_identity.NAME
    return records


def deltas(scene, records):
    changes = {}
    for saved in records:
        obj = scene.objects.get(saved["owner"])
        if (obj is None or obj.modifiers or obj.constraints or obj.data.shape_keys
                or len(obj.data.vertices) != len(saved["positions"])
                or not vertex_identity.in_order(obj, saved)
                or clump_positions.normal_state(obj) != saved["normals"]):
            return None
        for vertex, original, targets in zip(obj.data.vertices, saved["positions"],
                                             saved["targets"]):
            delta = tuple(float(a) - b for a, b in zip(vertex.co, original))
            if not all(math.isfinite(value) for value in delta):
                raise ValueError("Model position edit contains a non-finite value")
            if any(delta) and saved["has_normals"] and saved["normals"]["custom"] is None:
                return None
            for target in targets:
                key = tuple(target)
                if key in changes and changes[key] != delta:
                    return None
                changes[key] = delta
    return changes


def baseline(scene, records, saved, export, path):
    from . import clump_source
    reference = scene.get(clump_source.SOURCE)
    current = {r["owner"]: [list(v.co) for v in scene.objects[r["owner"]].data.vertices]
               for r in records}
    descriptor, temporary = tempfile.mkstemp(suffix=".glb", dir=os.path.dirname(str(path)))
    os.close(descriptor)
    try:
        if clump_source.SOURCE in scene:
            del scene[clump_source.SOURCE]
        for record in records:
            obj = scene.objects[record["owner"]]
            for vertex, position in zip(obj.data.vertices, record["positions"]):
                vertex.co = position
            obj.data.update()
        result, _ = export(temporary)
        return "FINISHED" in result and clump_source.signature(temporary) == saved["signature"]
    finally:
        for record in records:
            obj = scene.objects[record["owner"]]
            for vertex, position in zip(obj.data.vertices, current[obj.name]):
                vertex.co = position
            obj.data.update()
        if reference is not None:
            scene[clump_source.SOURCE] = reference
        if os.path.exists(temporary):
            os.remove(temporary)


def restore(path, scene, saved, export=None):
    records = saved.get("rigid_positions")
    if not records or export is None:
        return False
    changes = deltas(scene, records)
    if changes is None or not baseline(scene, records, saved, export, path):
        return False
    from . import clump_source
    raw = clump_source.source_bytes(saved)
    if hashlib.sha256(raw).hexdigest() != saved["source_hash"]:
        raise ValueError("Stored model source is corrupt; reimport the original")
    length = struct.unpack_from("<I", raw, 12)[0]
    document = json.loads(raw[20:20 + length],
                          parse_int=lambda value: -0.0 if value == "-0" else int(value))
    binary = bytearray(raw[28 + length:])
    changed = set()
    for (index, vertex), delta in changes.items():
        if not any(delta):
            continue
        accessor = document["accessors"][index]
        if vertex < 0 or vertex >= accessor["count"]:
            return False
        view = document["bufferViews"][accessor["bufferView"]]
        offset = (view.get("byteOffset", 0) + accessor.get("byteOffset", 0)
                  + vertex * view.get("byteStride", 12))
        original = struct.unpack_from("<3f", binary, offset)
        change = (delta[0], delta[2], -delta[1])
        struct.pack_into("<3f", binary, offset, *(a + b for a, b in zip(original, change)))
        changed.add(index)
    for index in changed:
        rows = shared_faces._rows(document, binary, index)
        values = [struct.unpack("<3f", row) for row in rows]
        document["accessors"][index]["min"] = [min(v[i] for v in values) for i in range(3)]
        document["accessors"][index]["max"] = [max(v[i] for v in values) for i in range(3)]
    glb_file.write(path, document, bytes(binary))
    return True
