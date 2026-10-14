"""Restore original input times without restoring edited output values."""

import bisect
import copy
import struct


def values(document, binary, index):
    accessor = document["accessors"][index]
    width = {"SCALAR": 1, "VEC3": 3, "VEC4": 4}.get(accessor["type"])
    if width is None or accessor["componentType"] != 5126 or "sparse" in accessor:
        return None
    view = document["bufferViews"][accessor["bufferView"]]
    if view.get("buffer", 0) != 0:
        return None
    start = view.get("byteOffset", 0) + accessor.get("byteOffset", 0)
    stride = view.get("byteStride", width * 4)
    return [struct.unpack_from("<" + "f" * width, binary, start + i * stride)
            for i in range(accessor["count"])]


def restore(document, binary, exported, original, unchanged_frames=(), rate=24):
    if exported.get("interpolation", "LINEAR") != original.get("interpolation", "LINEAR"):
        return None
    wanted = values(document, binary, original["input"])
    times = values(document, binary, exported["input"])
    output = values(document, binary, exported["output"])
    if not wanted or not times or not output or len(times) != len(output):
        return None
    times = [row[0] for row in times]
    if any(a >= b for a, b in zip(times, times[1:])):
        return None
    rows = []
    originals = values(document, binary, original["output"])
    if not originals or len(originals) != len(wanted):
        return None
    kept = []
    for original_index, row in enumerate(wanted):
        position = bisect.bisect_left(times, row[0])
        candidates = [i for i in (position - 1, position) if 0 <= i < len(times)]
        index = min(candidates, key=lambda i: abs(times[i] - row[0]))
        if abs(times[index] - row[0]) > 1e-6:
            return None
        frame = struct.unpack("<f", struct.pack("<f", row[0] * rate))[0]
        if frame in unchanged_frames:
            rows.append(originals[original_index])
            kept.append(original_index)
        else:
            rows.append(output[index])
    accessor = copy.deepcopy(document["accessors"][exported["output"]])
    if accessor["type"] != document["accessors"][original["output"]]["type"]:
        return None
    offset = (len(binary) + 3) & ~3
    packed = b"".join(struct.pack("<" + "f" * len(row), *row) for row in rows)
    binary += b"\0" * (offset - len(binary)) + packed
    accessor.pop("byteOffset", None)
    accessor.pop("min", None)
    accessor.pop("max", None)
    accessor["count"] = len(rows)
    accessor["bufferView"] = len(document["bufferViews"])
    document["bufferViews"].append({"buffer": 0, "byteOffset": offset, "byteLength": len(packed)})
    sampler = copy.deepcopy(exported)
    sampler["input"] = original["input"]
    sampler["output"] = len(document["accessors"])
    document["accessors"].append(accessor)
    original_data = original.get("extras", {}).get("gtasa", {})
    data = sampler.setdefault("extras", {}).setdefault("gtasa", {})
    data.pop("storedValues", None)
    for key in ("start", "storedTimes"):
        data.pop(key, None)
        if key in original_data:
            data[key] = copy.deepcopy(original_data[key])
    stored = [entry for entry in original_data.get("storedValues", []) if entry[0] in kept]
    if stored:
        data["storedValues"] = copy.deepcopy(stored)
    return sampler, binary


def apply(document, binary, exported, retained):
    targets = {(c["target"]["node"], c["target"]["path"]): c for c in exported["channels"]}
    kept = []
    for channel in retained["channels"]:
        if not channel.pop("_rs_timing_only", False):
            kept.append(channel)
            continue
        target = channel["target"]
        found = targets.get((target["node"], target["path"]))
        if found is None:
            continue
        restored = restore(document, binary, exported["samplers"][found["sampler"]],
                           retained["samplers"][channel["sampler"]],
                           channel.pop("_rs_unchanged_frames", ()), channel.pop("_rs_rate", 24))
        if restored is not None:
            sampler, binary = restored
            channel["sampler"] = len(retained["samplers"])
            retained["samplers"].append(sampler)
            kept.append(channel)
    retained["channels"] = kept
    document["buffers"][0]["byteLength"] = len(binary)
    return binary
