"""Select unchanged imported channels and combine their exported streams."""

import copy
import hashlib
import json

from . import gtasa_data

PROPERTIES = {"rotation": "rotation_quaternion", "translation": "location", "scale": "scale"}


def digest(value):
    return hashlib.sha256(json.dumps(value, sort_keys=True,
                                    separators=(",", ":")).encode()).hexdigest()


def action_states(entries):
    result = {}
    for entry in entries:
        groups = {}
        for curve in entry[4]:
            groups.setdefault(curve[1], []).append(curve)
        result[entry[0]] = {"metadata": digest(entry[:4] + entry[5:]),
                            "paths": {path: digest(curves) for path, curves in groups.items()}}
    return result


def source_paths(document, scene, binding):
    bones = {}
    for obj in scene.objects:
        if obj.type == "ARMATURE":
            for bone in obj.pose.bones:
                node = {"name": bone.name, "extras": {"gtasa": gtasa_data.read(bone.bone) or {}}}
                bones.setdefault(binding(node), []).append(bone)
    result = {}
    for clip in document["animations"]:
        paths = []
        for channel in clip["channels"]:
            target = channel["target"]
            matches = bones.get(binding(document["nodes"][target["node"]]), [])
            prop = PROPERTIES.get(target["path"])
            paths.append(matches[0].path_from_id(prop) if len(matches) == 1 and prop else None)
        result[clip["name"]] = paths
    return result


def selected(clip, paths, before, current):
    if not before or not current or before["metadata"] != current["metadata"]:
        return None
    if set(current["paths"]) - set(before["paths"]):
        return None
    indexes = [index for index, path in enumerate(paths)
               if path is not None and before["paths"].get(path, digest([])) ==
               current["paths"].get(path, digest([]))]
    if not indexes:
        return None
    result = copy.deepcopy(clip)
    result["channels"] = [result["channels"][index] for index in indexes]
    samplers = {}
    for channel in result["channels"]:
        samplers.setdefault(channel["sampler"], len(samplers))
        channel["sampler"] = samplers[channel["sampler"]]
    result["samplers"] = [result["samplers"][index] for index in samplers]
    return result


def combine(exported, retained):
    result = copy.deepcopy(exported)
    offset = len(result["samplers"])
    channels = copy.deepcopy(retained["channels"])
    for channel in channels:
        channel["sampler"] += offset
    keys = {(channel["target"]["node"], channel["target"]["path"]) for channel in channels}
    result["channels"] = [channel for channel in result["channels"]
                          if (channel["target"]["node"], channel["target"]["path"]) not in keys]
    result["channels"].extend(channels)
    result["samplers"].extend(retained["samplers"])
    if "extras" in retained:
        result["extras"] = copy.deepcopy(retained["extras"])
    return result
