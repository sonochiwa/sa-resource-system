"""Carry authored rigid rest deltas onto original affine joint frames."""

import copy
import struct

import numpy as np
from mathutils import Matrix, Quaternion, Vector

from . import geometry_storage
from . import shared_faces

REST_PRECISION = 8e-6


def axes():
    return Matrix(((1, 0, 0, 0), (0, 0, -1, 0), (0, 1, 0, 0), (0, 0, 0, 1)))


def matrix(values):
    return Matrix(np.asarray(values).reshape((4, 4), order="F").tolist())


def flatten(value):
    return [float(value[row][column]) for column in range(4) for row in range(4)]


def node_matrix(node):
    if "matrix" in node:
        return matrix(node["matrix"])
    rotation = node.get("rotation", [0, 0, 0, 1])
    return Matrix.LocRotScale(Vector(node.get("translation", [0, 0, 0])),
        Quaternion((rotation[3], *rotation[:3])), Vector(node.get("scale", [1, 1, 1])))


def retarget(local, desired):
    location, rotation, _ = desired.decompose()
    _, old_rotation, _ = local.decompose()
    rotation.normalize()
    old_rotation.normalize()
    value = rotation.to_matrix().to_4x4() @ old_rotation.to_matrix().to_4x4().inverted() @ local
    value.translation = location
    for _ in range(24):
        actual = value.decompose()[1].normalized()
        if np.max(np.abs(np.asarray(actual.to_matrix()) - rotation.to_matrix())) < 5e-7:
            return value
        correction = (rotation @ actual.conjugated()).to_matrix().to_4x4()
        value = correction @ value
        value.translation = location
    raise ValueError("Edited rest rotation cannot be recovered from the source affine frame")


def imported_frames(source, binary, record):
    skin = source["skins"][record["skin"]]
    joints = skin["joints"]
    conversion = axes()
    rows = shared_faces._rows(source, binary, skin["inverseBindMatrices"])
    inverse = {j: conversion @ matrix(struct.unpack("<16f", row)) @ conversion.inverted()
               for j, row in zip(joints, rows)}
    parents = {child: i for i, node in enumerate(source["nodes"]) for child in node.get("children", [])}
    anchor = skin.get("skeleton")
    if anchor in inverse:
        anchor = parents.get(anchor)
    binds, edits = {}, {}
    pretty = Quaternion((2 ** -.5, 2 ** -.5, 0, 0))

    def visit(joint):
        if joint in binds:
            return binds[joint]
        parent = parents.get(joint)
        if parent not in inverse and parent is not None and parent != anchor:
            local = conversion @ node_matrix(source["nodes"][joint]) @ conversion.inverted()
        else:
            local = (inverse[parent] if parent in inverse else Matrix.Identity(4)) @ inverse[joint].inverted()
        location, rotation, _ = local.decompose()
        value = Matrix.Translation(location) @ rotation.to_matrix().to_4x4()
        binds[joint] = (visit(parent) if parent in inverse else Matrix.Identity(4)) @ value
        edit_location = pretty.conjugated() @ location if parent in inverse else location
        edit_rotation = ((pretty.conjugated() @ rotation @ pretty) if parent in inverse else rotation @ pretty)
        edits[joint] = (edits[parent] if parent in inverse else Matrix.Identity(4)) @ (
            Matrix.Translation(edit_location) @ edit_rotation.to_matrix().to_4x4())
        return binds[joint]

    matrices, rest = [], {}
    for joint, name in zip(joints, record["affine"]["names"]):
        matrices.append(list(map(list, visit(joint) @ inverse[joint])))
        value = edits[joint]
        y = value.col[1].to_3d().normalized()
        z = value.col[2].to_3d()
        x = y.cross(z).normalized()
        z = x.cross(y).normalized()
        frame = Matrix((x, y, z)).transposed().to_4x4()
        frame.translation = value.translation
        rest[name] = frame
    return matrices, rest


def imported_matrices(source, binary, record):
    return imported_frames(source, binary, record)[0]


def transfer(source, binary, record, saved, current):
    affine = record["affine"]
    joints, names = affine["joints"], affine["names"]
    skin = source["skins"][record["skin"]]
    if skin["joints"] != joints or "inverseBindMatrices" not in skin:
        return None
    rows = shared_faces._rows(source, binary, skin["inverseBindMatrices"])
    if rows is None or len(rows) != len(joints):
        return None
    conversion = axes()
    inverse = {joint: conversion @ matrix(struct.unpack("<16f", row)) @ conversion.inverted()
               for joint, row in zip(joints, rows)}
    parents = {child: i for i, node in enumerate(source["nodes"]) for child in node.get("children", [])}
    original = {joint: Matrix(value) for joint, value in zip(joints, affine["binds"])}
    target = {joint: Matrix(current[name]["matrix"]) @ Matrix(saved[name]["matrix"]).inverted()
              @ original[joint] for joint, name in zip(joints, names)}
    corrected, visiting = {}, set()
    anchor = skin.get("skeleton")
    if anchor in inverse:
        anchor = parents.get(anchor)

    def visit(joint):
        if joint in corrected:
            return corrected[joint]
        if joint in visiting:
            raise ValueError("Rest skeleton has a cyclic hierarchy")
        visiting.add(joint)
        parent = parents.get(joint)
        after = target[parent] if parent in target else Matrix.Identity(4)
        local = (inverse[parent] if parent in inverse else Matrix.Identity(4)) @ inverse[joint].inverted()
        desired = after.inverted() @ target[joint]
        if parent not in inverse and parent is not None and parent != anchor:
            frame = conversion @ node_matrix(source["nodes"][joint]) @ conversion.inverted()
            delta = retarget(frame, desired) @ frame.inverted()
            changed = delta @ local
        else:
            changed = retarget(local, desired)
            delta = changed @ local.inverted()
        updated = (visit(parent).inverted() if parent in inverse else Matrix.Identity(4)) @ changed
        corrected[joint] = updated.inverted()
        node = source["nodes"][joint]
        value = conversion.inverted() @ delta @ conversion @ node_matrix(node)
        for key in ("translation", "rotation", "scale"):
            node.pop(key, None)
        node["matrix"] = flatten(value)
        visiting.remove(joint)
        return corrected[joint]

    for joint in joints:
        visit(joint)
    index = skin["inverseBindMatrices"]
    values = [struct.pack("<16f", *flatten(conversion.inverted() @ corrected[j] @ conversion)) for j in joints]
    added = shared_faces._add_accessor(source, binary, source["accessors"][index], values)
    skin["inverseBindMatrices"] = geometry_storage.install(source, index, added)
    result = copy.deepcopy(record)
    result["affine"]["previous"] = record["affine"]["matrices"]
    result["affine"]["rest"] = True
    result["affine"]["matrices"] = imported_matrices(source, binary, record)
    return result


def apply(source, binary, record, saved, current):
    candidate = copy.deepcopy(current)
    for _ in range(12):
        document, payload = copy.deepcopy(source), bytearray(binary)
        result = transfer(document, payload, record, saved, candidate)
        if result is None:
            return None
        _, rest = imported_frames(document, payload, record)
        error = max(float(np.max(np.abs(np.asarray(rest[name]) - value["matrix"])))
                    for name, value in current.items())
        if error < REST_PRECISION:
            source.clear()
            source.update(document)
            binary[:] = payload
            return result
        for name, value in current.items():
            correction = Matrix(value["matrix"]) @ rest[name].inverted()
            candidate[name]["matrix"] = list(map(list, correction @ Matrix(candidate[name]["matrix"])))
    raise ValueError("Edited rest skeleton exceeds the affine reconstruction precision")
