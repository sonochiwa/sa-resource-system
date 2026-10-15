"""Reconstruct edited skin streams under the unchanged source skeleton."""

import struct
import hashlib

import numpy as np

from . import shared_faces
from . import skin_affine
from . import clump_positions
from . import topology_streams as streams


def vector(value):
    return struct.pack("<3f", value[0], value[2], -value[1])


def geometry(obj):
    mesh = obj.data
    values = (np.asarray([len(mesh.vertices), len(mesh.loops), len(mesh.polygons)], dtype="<u8").tobytes(),
              np.asarray([list(v.co) for v in mesh.vertices], dtype="<f4").tobytes(),
              np.asarray([loop.vertex_index for loop in mesh.loops], dtype="<u4").tobytes(),
              np.asarray([[face.loop_start, face.loop_total] for face in mesh.polygons], dtype="<u4").tobytes())
    return hashlib.sha256(b"".join(values)).hexdigest()


def row(key, raw, state, record, saved, previous, original, current):
    index = state["origin"]
    if state.get("source_skin") and key in ("JOINTS_0", "WEIGHTS_0"):
        return previous[record["vertices"][index]]
    if (index is not None and key not in ("POSITION", "NORMAL", "JOINTS_0", "WEIGHTS_0") and
            raw.hex() in saved["rows"][key][index]):
        return previous[record["vertices"][index]]
    if key == "NORMAL" and state.get("retained_normal") is not None:
        return state["retained_normal"]
    if index is not None and state["same_weights"] and not state.get("rest"):
        source = previous[record["vertices"][index]]
        if key == "POSITION":
            return streams.moved_position(index, record, source, {index: state["position"]})
        if key in ("JOINTS_0", "WEIGHTS_0") or raw.hex() in saved["rows"][key][index]:
            return source
    if key == "POSITION":
        return vector(state["inverse"] @ (state["position"] - state["translation"]))
    if key == "NORMAL":
        x, y, z = struct.unpack("<3f", raw)
        normal = state["inverse"] @ np.asarray([x, -z, y])
        length = np.linalg.norm(normal)
        if not np.isfinite(length) or length == 0:
            raise ValueError("Edited skin has a zero or non-finite normal")
        return vector(normal / length)
    if key == "JOINTS_0":
        code = {5121: "B", 5123: "H"}[original["componentType"]]
        return struct.pack("<" + code * 4, *state["joints"])
    if key == "WEIGHTS_0":
        return struct.pack("<4f", *state["weights"])
    if any(original.get(field) != current.get(field)
           for field in ("componentType", "type", "normalized")):
        return None
    return raw


def retained_normal(state, record, previous):
    index = state["origin"]
    matrices = record["affine"].get("previous")
    if index is None or not state["same_weights"] or matrices is None:
        return None
    raw = previous[record["vertices"][index]]
    x, y, z = struct.unpack("<3f", raw)
    vector = np.asarray([x, -z, y], dtype=np.float32)
    matrix = np.zeros((3, 3), dtype=np.float32)
    total = np.float32(0)
    for joint, weight in zip(state["joints"], state["weights"]):
        matrix += np.float32(weight) * np.asarray(matrices[joint], dtype=np.float32)[:3, :3]
        total += np.float32(weight)
    before, after = (matrix / total) @ vector, state["linear"] @ vector
    lengths = np.linalg.norm(before), np.linalg.norm(after)
    if min(lengths) > 0 and np.isfinite(lengths).all() and np.max(np.abs(
            before / lengths[0] - after / lengths[1])) <= 1e-5:
        return raw
    return None


def source_rows(previous, accessor):
    code = {5121: "B", 5123: "H"}[accessor["componentType"]]
    return [(list(struct.unpack("<" + code * 4, joints)), list(struct.unpack("<4f", weights)))
            for joints, weights in zip(previous["JOINTS_0"], previous["WEIGHTS_0"])]


def layout(document, item):
    if not streams.layout(document, item) or "TANGENT" in item["attributes"]:
        return False
    joints = document["accessors"][item["attributes"]["JOINTS_0"]]
    weights = document["accessors"][item["attributes"]["WEIGHTS_0"]]
    return (joints["componentType"] in (5121, 5123) and joints["type"] == "VEC4" and
            not joints.get("normalized") and weights["componentType"] == 5126 and
            weights["type"] == "VEC4" and not weights.get("normalized"))


def merge(source, source_binary, document, binary, obj, record, saved):
    original, item = streams.primitive(source), streams.primitive(document)
    if (original is None or item is None or not layout(source, original) or
            not streams.layout(document, item)):
        return None
    previous, current = streams.rows(source, source_binary, original), streams.rows(document, binary, item)
    if (previous is None or current is None or streams.TAG not in current or
            set(current) - {streams.TAG} != set(saved["rows"]) or
            not set(previous).issubset(saved["rows"]) or
            len(source["skins"][0]["joints"]) != len(record["affine"]["names"])):
        return None
    ids = streams.identities(current[streams.TAG], len(obj.data.vertices))
    if not ids or any(len(values) != len(ids) for values in current.values()):
        return None
    original_skin = source_rows(previous, source["accessors"][original["attributes"]["JOINTS_0"]])
    states = skin_affine.points(obj, record, saved["weights"]["vertices"], original_skin)
    if ("NORMAL" in previous and record["affine"].get("rest") and
            geometry(obj) == saved.get("geometry") and
            clump_positions.normal_state(obj) == record["normals"]):
        for state in states:
            state["retained_normal"] = retained_normal(state, record, previous["NORMAL"])
    result = {key: [] for key in previous}
    unique, mapping = {}, []
    for number, vertex in enumerate(ids):
        values = [row(key, current[key][number], states[vertex], record, saved, previous[key],
                      source["accessors"][original["attributes"][key]],
                      document["accessors"][item["attributes"][key]]) for key in previous]
        if any(value is None for value in values):
            return None
        encoded = tuple(values)
        if encoded not in unique:
            unique[encoded] = len(unique)
            for key, value in zip(result, values):
                result[key].append(value)
        mapping.append(unique[encoded])
    indices = shared_faces._indices(document, binary, item, len(ids))
    if indices is None:
        return None
    triangles = [[mapping[index] for index in indices[i:i + 3]] for i in range(0, len(indices), 3)]
    if saved["reverse"]:
        triangles = [triangle[::-1] for triangle in triangles]
    return result, triangles


def used_joints(document, obj):
    data = streams.primitive(document).get("extras", {}).get("gtasa", {})
    if data.get("usedJoints"):
        used = {group.group for vertex in obj.data.vertices for group in vertex.groups if group.weight > 0}
        data["usedJoints"] += sorted(used - set(data["usedJoints"]))
