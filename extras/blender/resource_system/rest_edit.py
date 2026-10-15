"""Check supported rest changes against an unedited skeleton export."""

from contextlib import contextmanager
import copy
import json
import struct

import bpy
from mathutils import Matrix
import numpy as np

from . import ped_parts
from . import rest_guard
from . import rig_transform

BASELINE_TOLERANCE = 3e-6
POSE_FIELDS = ("rotation_mode", "location", "scale", "rotation_euler",
               "rotation_quaternion", "rotation_axis_angle")


def note(scene, record):
    if record is None or not (record.get("affine") or {}).get("binds"):
        return None
    obj = scene.objects.get(record["owner"])
    rig = ped_parts.armature(obj) if obj is not None else None
    if rig is None:
        return None
    return {"bones": rest_guard.snapshot(rig),
            "lengths": {bone.name: bone.length for bone in rig.data.bones},
            "geometry": geometry(rig)}


def changed(scene, saved):
    record, baseline = saved.get("positions"), saved.get("rig_edit")
    if record is None or baseline is None:
        return False
    obj = scene.objects.get(record["owner"])
    rig = ped_parts.armature(obj) if obj is not None else None
    return rig is None or rest_guard.snapshot(rig) != baseline["bones"]


def eligible(scene, saved):
    record, baseline = saved["positions"], saved["rig_edit"]
    obj = scene.objects.get(record["owner"])
    rig = ped_parts.armature(obj) if obj is not None else None
    if rig is None or rig.constraints or any(bone.constraints for bone in rig.pose.bones):
        return None
    current = rest_guard.snapshot(rig)
    if (current.keys() != baseline["bones"].keys() or
            any(value["parent"] != baseline["bones"][name]["parent"] for name, value in current.items()) or
            set(record["affine"]["names"]) != set(current)):
        return None
    return {"rig": rig, "owner": obj, "current": current, **baseline}


def matches(current, original):
    if original is None:
        return False
    current, original = copy.deepcopy(current), copy.deepcopy(original)
    if len(current.get("nodes", [])) != len(original.get("nodes", [])):
        return False
    for before, after in zip(original.get("nodes", []), current.get("nodes", [])):
        if not np.allclose(rig_transform.node_matrix(before), rig_transform.node_matrix(after),
                           atol=BASELINE_TOLERANCE, rtol=0):
            return False
        for value in (before, after):
            for key in ("matrix", "translation", "rotation", "scale"):
                value.pop(key, None)
    if len(current.get("skins", [])) != len(original.get("skins", [])):
        return False
    for before, after in zip(original.get("skins", []), current.get("skins", [])):
        left, right = before.pop("inverseBindMatrices", None), after.pop("inverseBindMatrices", None)
        if left is None or right is None or len(left) != len(right):
            return False
        if not np.allclose([struct.unpack("<16f", bytes.fromhex(v)) for v in left],
                           [struct.unpack("<16f", bytes.fromhex(v)) for v in right],
                           atol=BASELINE_TOLERANCE, rtol=0):
            return False
    return json.dumps(current, sort_keys=True) == json.dumps(original, sort_keys=True)


@contextmanager
def disposable(rig):
    original, active = rig.data, bpy.context.view_layer.objects.active
    selected = list(bpy.context.selected_objects)
    poses = {bone.name: {key: getattr(bone, key) if key == "rotation_mode" else tuple(getattr(bone, key))
                         for key in POSE_FIELDS} for bone in rig.pose.bones}
    duplicate = original.copy()
    try:
        rig.data = duplicate
        bpy.context.view_layer.objects.active = rig
        rig.select_set(True)
        yield duplicate
    finally:
        if rig.mode == "EDIT":
            bpy.ops.object.mode_set(mode="OBJECT")
        rig.data = original
        for name, values in poses.items():
            for key, value in values.items():
                setattr(rig.pose.bones[name], key, value)
        for obj in bpy.context.selected_objects:
            obj.select_set(False)
        for obj in selected:
            obj.select_set(True)
        bpy.context.view_layer.objects.active = active
        bpy.data.armatures.remove(duplicate)


def geometry(rig):
    with disposable(rig) as data:
        bpy.ops.object.mode_set(mode="EDIT")
        result = {bone.name: {"head": list(bone.head), "tail": list(bone.tail),
                              "roll": bone.roll, "connect": bone.use_connect}
                  for bone in data.edit_bones}
        bpy.ops.object.mode_set(mode="OBJECT")
    return result


@contextmanager
def baseline(state):
    with disposable(state["rig"]) as data:
        bpy.ops.object.mode_set(mode="EDIT")
        raw = state.get("geometry")
        if raw is not None:
            for bone in data.edit_bones:
                bone.use_connect = False
            for name, value in raw.items():
                bone = data.edit_bones[name]
                bone.head, bone.tail, bone.roll = value["head"], value["tail"], value["roll"]
            for name, value in raw.items():
                data.edit_bones[name].use_connect = value["connect"]
        else:
            for name, value in state["bones"].items():
                bone = data.edit_bones[name]
                bone.matrix = Matrix(value["matrix"])
                bone.length = state["lengths"][name]
        bpy.ops.object.mode_set(mode="OBJECT")
        yield
