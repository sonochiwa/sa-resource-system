"""Reject edits Blender cannot transfer to imported affine joint frames."""

import struct

import numpy as np

from . import ped_parts
from . import shared_faces


def affine(matrix):
    linear = np.asarray(matrix, dtype=float).reshape((4, 4), order="F")[:3, :3]
    return (not np.isfinite(linear).all() or
            not np.allclose(linear.T @ linear, np.eye(3), atol=1e-5, rtol=0) or
            not np.isclose(np.linalg.det(linear), 1, atol=1e-5, rtol=0))


def unsafe(document, binary, index):
    skin = document["skins"][index]
    for joint in skin["joints"]:
        node = document["nodes"][joint]
        if ("matrix" in node and affine(node["matrix"])) or any(
                abs(value - 1) > 1e-5 for value in node.get("scale", [1, 1, 1])):
            return True
    accessor = skin.get("inverseBindMatrices")
    rows = shared_faces._rows(document, binary, accessor) if accessor is not None else []
    return bool(rows and any(affine(struct.unpack("<16f", row)) for row in rows))


def snapshot(rig):
    return {bone.name: {"parent": bone.parent.name if bone.parent else None,
                        "matrix": [list(row) for row in bone.matrix_local]}
            for bone in rig.data.bones}


def note(scene, document, binary, record):
    if record is None or record.get("skin") is None:
        return None
    obj = scene.objects.get(record["owner"])
    rig = ped_parts.armature(obj) if obj is not None else None
    if rig is None or not unsafe(document, binary, record["skin"]):
        return None
    return {"owner": obj.name, "rig": rig.name, "bones": snapshot(rig)}


def check(scene, saved):
    record = saved.get("rest_rig")
    if record is None:
        return
    obj = scene.objects.get(record["owner"])
    rig = ped_parts.armature(obj) if obj is not None else None
    if rig is None or snapshot(rig) != record["bones"]:
        raise ValueError("Cannot export changed rest bones from mirrored, scaled or sheared "
                         "source joints; restore the imported rest skeleton. "
                         "Mesh and weight edits can keep the original skeleton.")
