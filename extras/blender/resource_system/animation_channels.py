"""Select unchanged imported channels and combine their exported streams."""

import copy
import hashlib
import json

from . import gtasa_data

PROPERTIES = {"rotation": "rotation_quaternion", "translation": "location", "scale": "scale"}


def digest(value):
    return hashlib.sha256(json.dumps(value, sort_keys=True,
                                    separators=(",", ":")).encode()).hexdigest()


def key_states(curves):
    frames = {}
    for curve in curves:
        for key in curve[5]:
            frames.setdefault(str(key[0][0]), []).append((curve[2], key))
    return {frame: digest(values) for frame, values in frames.items()}


def action_states(entries, rate=24):
    result = {}
    for entry in entries:
        groups = {}
        for curve in entry[4]:
            groups.setdefault(curve[1], []).append(curve)
        result[entry[0]] = {"metadata": digest(entry[:4] + entry[5:]),
                            "paths": {path: digest(curves) for path, curves in groups.items()},
                            "times": {path: digest([(c[:5], [(k[0][0], k[1][0], k[2][0], k[3:])
                                                for k in c[5]]) for c in curves])
                                      for path, curves in groups.items()},
                            "keys": {path: key_states(curves) for path, curves in groups.items()},
                            "rate": rate}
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
    unchanged = [index for index, path in enumerate(paths)
               if path is not None and before["paths"].get(path, digest([])) ==
               current["paths"].get(path, digest([]))]
    timed = [index for index, path in enumerate(paths) if index not in unchanged and
             path in before.get("times", {}) and before["times"][path] ==
             current.get("times", {}).get(path)]
    indexes = unchanged + timed
    if not indexes:
        return None
    result = copy.deepcopy(clip)
    result["channels"] = [result["channels"][index] for index in indexes]
    for position, index in enumerate(indexes):
        if index in timed:
            result["channels"][position]["_rs_timing_only"] = True
            path = paths[index]
            keys = before.get("keys", {}).get(path, {})
            result["channels"][position]["_rs_unchanged_frames"] = [
                float(frame) for frame, value in keys.items()
                if current.get("keys", {}).get(path, {}).get(frame) == value]
            result["channels"][position]["_rs_rate"] = before.get("rate", 24)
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
