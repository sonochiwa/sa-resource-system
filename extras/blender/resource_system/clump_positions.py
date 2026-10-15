"""Transfer position edits back through the imported skin correction."""

import contextlib
import hashlib
import json
import os
import struct
import tempfile

import numpy as np

from . import glb_file
from . import clump_normals
from . import clump_uv
from . import clump_colours
from . import ped_parts
from . import shared_faces
from . import vertex_identity


def imported_vertices(gltf, mappings, count):
    if not mappings:
        return {}
    from io_scene_gltf2.io.imp.gltf2_io_binary import BinaryData
    candidates = []
    for mesh in gltf.data.meshes:
        indices = {primitive.attributes.get("POSITION") for primitive in mesh.primitives}
        if len(indices) != 1:
            continue
        index = next(iter(indices))
        mapping = mappings.get(index)
        if mapping is None:
            continue
        rows = [BinaryData.decode_accessor(gltf, primitive.indices).reshape(-1)
                if primitive.indices is not None else np.arange(len(mapping["vertices"]))
                for primitive in mesh.primitives]
        used = np.unique(np.concatenate(rows))
        if len(used) == count:
            candidates.append({"source_accessor": mapping["accessor"],
                               "vertices": [mapping["vertices"][int(i)] for i in used]})
    return candidates[0] if len(candidates) == 1 else {"vertices": []}


@contextlib.contextmanager
def captured(mappings=None):
    from io_scene_gltf2.blender.imp import mesh
    original = mesh.skin_into_bind_pose
    records = []

    def capture(gltf, skin_idx, vert_joints, vert_weights, locs, vert_normals):
        from . import skin_affine
        affine = skin_affine.capture(gltf, skin_idx)
        count = len(locs[0])
        probes = [np.zeros((count, 3), dtype=np.float32) for _ in range(4)]
        for axis in range(3):
            probes[axis + 1][:, axis] = 1
        locs.extend(probes)
        try:
            original(gltf, skin_idx, vert_joints, vert_weights, locs, vert_normals)
            linear = np.stack([probes[i + 1] - probes[0] for i in range(3)], axis=2)
            try:
                inverse = np.linalg.inv(linear)
            except np.linalg.LinAlgError:
                return
            if np.isfinite(inverse).all():
                records.append({"skin": skin_idx, "positions": locs[0].tolist(),
                                "inverse": inverse.tolist(), "affine": affine,
                                **imported_vertices(gltf, mappings, count)})
        finally:
            del locs[-4:]

    mesh.skin_into_bind_pose = capture
    try:
        yield records
    finally:
        mesh.skin_into_bind_pose = original


def normal_state(obj):
    attribute = obj.data.attributes.get("custom_normal")
    return {"custom": [list(item.value) for item in attribute.data] if attribute else None,
            "smooth": [face.use_smooth for face in obj.data.polygons],
            "sharp": {name: [item.value for item in obj.data.attributes[name].data]
                      for name in ("sharp_face", "sharp_edge") if name in obj.data.attributes}}


def modifiers(obj):
    if not obj.modifiers:
        return []
    if len(obj.modifiers) != 1 or obj.modifiers[0].type != "ARMATURE":
        return None
    mod = obj.modifiers[0]
    return [mod.object.name if mod.object else None, mod.use_vertex_groups,
            mod.use_bone_envelopes, mod.use_deform_preserve_volume, mod.show_viewport, mod.show_render]


def model_nodes(document):
    return [node for node in document.get("nodes", []) if "mesh" in node
            and not any(key in node.get("extras", {}).get("gtasa", {})
                        for key in ("collision", "corona", "effect"))]


def rigid_primitive(document, binary, primitive, mappings):
    if primitive.get("mode", 4) != 4:
        return None
    index = primitive["attributes"]["POSITION"]
    accessor = document["accessors"][index]
    if accessor["componentType"] != 5126 or accessor["type"] != "VEC3":
        return None
    rows = shared_faces._rows(document, binary, index)
    indices = shared_faces._indices(document, binary, primitive, accessor["count"])
    if rows is None or indices is None or index not in mappings:
        return None
    used = sorted(set(indices))
    positions = [struct.unpack("<3f", rows[i]) for i in used]
    converted = [[x, -z, y] for x, y, z in positions]
    return {"positions": converted, "source_accessor": mappings[index]["accessor"],
            "vertices": [mappings[index]["vertices"][i] for i in used]}


def rigid_record(scene, path, mappings):
    owners = ped_parts.parts(scene)
    document, binary = glb_file.read(path)
    nodes = model_nodes(document)
    if len(owners) != 1 or len(nodes) != 1 or "skin" in nodes[0] or owners[0].modifiers:
        return []
    primitives = document["meshes"][nodes[0]["mesh"]]["primitives"]
    records = [rigid_primitive(document, binary, primitive, mappings) for primitive in primitives]
    if not records or any(record is None for record in records):
        return []
    if len({record["source_accessor"] for record in records}) != 1:
        return []
    positions = [position for record in records for position in record["positions"]]
    return [{"skin": None, "positions": positions, "complete_baseline": True,
             "inverse": [np.eye(3).tolist() for _ in positions],
             "source_accessor": records[0]["source_accessor"],
             "vertices": [index for record in records for index in record["vertices"]]}]


def note(scene, document, records):
    owners = ped_parts.parts(scene)
    nodes = model_nodes(document)
    if len(owners) != 1 or len(nodes) != 1 or len(records) != 1:
        return None
    obj, node, record = owners[0], nodes[0], records[0]
    if normal_state(obj) is None:
        return None
    primitives = document["meshes"][node["mesh"]]["primitives"]
    if (not primitives or node.get("skin") != record["skin"] or
            len({primitive["attributes"]["POSITION"] for primitive in primitives}) != 1):
        return None
    accessor = document["accessors"][primitives[0]["attributes"]["POSITION"]]
    vertices = record.get("vertices", list(range(accessor["count"])))
    if (len(vertices) != len(obj.data.vertices) or
            any(index < 0 or index >= accessor["count"] for index in vertices) or
            record.get("source_accessor", primitives[0]["attributes"]["POSITION"]) !=
            primitives[0]["attributes"]["POSITION"] or accessor["type"] != "VEC3" or
            accessor["componentType"] != 5126 or "sparse" in accessor or modifiers(obj) is None):
        return None
    if any(np.max(np.abs(np.asarray(v.co) - p)) > 1e-6
           for v, p in zip(obj.data.vertices, record["positions"])):
        return None
    if sum("mesh" in node for node in document.get("nodes", [])) != 1:
        record["complete_baseline"] = True
    record.update({"owner": obj.name, "accessor": primitives[0]["attributes"]["POSITION"],
                   "vertices": vertices,
                   "normals": normal_state(obj), "modifiers": modifiers(obj), "uv": clump_uv.snapshot(obj),
                   "colours": clump_colours.snapshot(obj)})
    return record


def signature(path):
    document, binary = glb_file.read(path)
    binary = bytearray(binary)
    for scene in document.get("scenes", []):
        scene.get("extras", {}).pop("_rs_clump_source", None)
        if not scene.get("extras"):
            scene.pop("extras", None)
    for mesh in document.get("meshes", []):
        for primitive in mesh["primitives"]:
            for name in ("POSITION", "NORMAL", "TANGENT"):
                index = primitive["attributes"].get(name)
                if index is None:
                    continue
                accessor = document["accessors"][index]
                accessor.pop("min", None)
                accessor.pop("max", None)
                view = document["bufferViews"][accessor["bufferView"]]
                width = {"VEC3": 12, "VEC4": 16}[accessor["type"]]
                start = view.get("byteOffset", 0) + accessor.get("byteOffset", 0)
                stride = view.get("byteStride", width)
                for row in range(accessor["count"]):
                    offset = start + row * stride
                    binary[offset:offset + width] = b"\0" * width
    return hashlib.sha256(json.dumps(document, sort_keys=True).encode() + binary).hexdigest()


def baseline_matches(path, scene, record, saved, export, shading=None, uv=None, colours=None):
    if export is None:
        return False
    from . import clump_source
    obj = scene.objects[record["owner"]]
    current = [list(vertex.co) for vertex in obj.data.vertices]
    reference = scene.get(clump_source.SOURCE)
    descriptor, temporary = tempfile.mkstemp(suffix=".glb", dir=os.path.dirname(str(path)))
    os.close(descriptor)
    try:
        if clump_source.SOURCE in scene:
            del scene[clump_source.SOURCE]
        for vertex, position in zip(obj.data.vertices, record["positions"]):
            vertex.co = position
        if shading is not None:
            clump_normals.set_custom(obj, record["normals"]["custom"])
        obj.data.update()
        with clump_uv.baseline(obj, record, uv), clump_colours.baseline(obj, record, colours):
            result, _ = export(temporary)
        return ("FINISHED" in result and
                clump_source.signature(temporary) == saved["signature"])
    finally:
        for vertex, position in zip(obj.data.vertices, current):
            vertex.co = position
        if shading is not None:
            clump_normals.set_custom(obj, shading["custom"])
        obj.data.update()
        if reference is not None:
            scene[clump_source.SOURCE] = reference
        if os.path.exists(temporary):
            os.remove(temporary)


def position_deltas(obj, record):
    vertices = record.get("vertices", list(range(len(record["positions"]))))
    if len(vertices) != len(obj.data.vertices):
        return None
    changes = {}
    for index, vertex in enumerate(obj.data.vertices):
        delta = np.asarray(vertex.co) - record["positions"][index]
        delta = np.asarray(record["inverse"][index]) @ delta
        if not np.isfinite(delta).all():
            raise ValueError("Model position edit contains a non-finite value")
        origin = vertices[index]
        if origin in changes and not np.array_equal(changes[origin], delta):
            return None
        changes[origin] = delta
    return changes


def restore(path, scene, saved, export=None):
    record = saved.get("positions")
    if not record:
        return False
    obj = scene.objects.get(record["owner"])
    if (obj is None or obj.data.shape_keys or obj.constraints or
            any(mod.type != "ARMATURE" for mod in obj.modifiers) or
            len(obj.data.vertices) != len(record["positions"]) or
            modifiers(obj) != record["modifiers"] or
            not vertex_identity.in_order(obj, record)):
        return False
    changes = position_deltas(obj, record)
    if changes is None:
        return False
    from . import clump_source
    raw = clump_source.source_bytes(saved)
    if hashlib.sha256(raw).hexdigest() != saved["source_hash"]:
        raise ValueError("Stored model source is corrupt; reimport the original")
    length = struct.unpack_from("<I", raw, 12)[0]
    document = json.loads(raw[20:20 + length],
                          parse_int=lambda value: -0.0 if value == "-0" else int(value))
    binary = bytearray(raw[28 + length:])
    shading = normal_state(obj)
    normals = clump_normals.changes(obj, record, document, shading)
    uv = clump_uv.changes(obj, record, document)
    colours = clump_colours.changes(obj, record, document)
    if normals is None or uv is None or colours is None:
        return False
    shading = shading if shading != record["normals"] else None
    if ((shading is not None or record.get("complete_baseline") or
            signature(path) != saved.get("position_signature")) and
            not baseline_matches(path, scene, record, saved, export, shading, uv, colours)):
        return False
    accessor = document["accessors"][record["accessor"]]
    view = document["bufferViews"][accessor["bufferView"]]
    start = view.get("byteOffset", 0) + accessor.get("byteOffset", 0)
    stride = view.get("byteStride", 12)
    for index, delta in changes.items():
        if index < 0 or index >= accessor["count"]:
            return False
        if not np.any(delta):
            continue
        change = (delta[0], delta[2], -delta[1])
        offset = start + index * stride
        source = struct.unpack_from("<3f", binary, offset)
        struct.pack_into("<3f", binary, offset, *(a + b for a, b in zip(source, change)))
    if any(np.any(delta) for delta in changes.values()):
        rows = [struct.unpack_from("<3f", binary, start + i * stride) for i in range(accessor["count"])]
        accessor["min"] = [min(row[i] for row in rows) for i in range(3)]
        accessor["max"] = [max(row[i] for row in rows) for i in range(3)]
    clump_normals.write(document, binary, normals)
    clump_uv.write(document, binary, uv)
    clump_colours.write(document, binary, colours)
    glb_file.write(path, document, bytes(binary))
    return True
