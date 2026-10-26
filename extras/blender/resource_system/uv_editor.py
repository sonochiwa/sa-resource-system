"""UV animation metadata and ordered parameter-key editing."""

import copy
import math
import struct

from . import asset_users, gtasa_data, schema, upgrade_setup

IDENTITY = (0., 1., 1., 0., 0., 0.)
LINEAR_IDENTITY = (1., 0., 0., 1., 0., 0.)
FLOAT_MAX = 3.4028234663852886e38


def shape_check(values):
    # Editing may contain incomplete keys; export checks playback separately.
    checked = copy.deepcopy(values)
    for entry in checked if isinstance(checked, list) else []:
        if not isinstance(entry, dict):
            continue
        duration = entry.get("duration")
        if type(duration) in (int, float) and 0 <= duration < .001:
            entry["duration"] = 1.
        keys = entry.get("keys")
        if isinstance(keys, list) and len(keys) < 2:
            if keys:
                keys.append(copy.deepcopy(keys[0]))
            else:
                entry.pop("keys")
    upgrade_setup.check(checked, schema.properties(schema.definition("material"))["uvAnimations"], "uvAnimations")


def playback_error(entry):
    def f32(number):
        if type(number) not in (int, float):
            raise ValueError("UV values must be numbers")
        value = struct.unpack("<f", struct.pack("<f", number))[0]
        if not math.isfinite(value):
            raise ValueError("UV values must fit finite 32-bit floats")
        return value
    try:
        duration = f32(entry["duration"]) if "duration" in entry else None
        if duration is not None and duration < f32(.001):
            return "duration must remain finite and at least 0.001 seconds as a 32-bit float"
        if "keys" not in entry:
            return ""
        keys = entry["keys"]
        if not isinstance(keys, list) or len(keys) < 2:
            return "inline keys need at least two frames"
        times = [f32(key["time"]) for key in keys]
        for key in keys:
            if len(key["uv"]) != 6:
                return "each key needs six UV values"
            for number in key["uv"]:
                f32(number)
        if any(t < 0 for t in times) or any(a > b for a, b in zip(times, times[1:])):
            return "key times must be nonnegative and in time order"
        nodes = next((i for i, t in enumerate(times) if t != 0), len(times))
        if nodes == 0 or nodes > 8 or len(times) // nodes < 2:
            return "start with one zero-time key per node, then a second per node"
        if duration is None and times[-1] < f32(.001):
            return "the inferred duration must be at least 0.001 seconds"
        return ""
    except (ValueError, OverflowError, KeyError, TypeError, struct.error) as error:
        return "invalid UV animation: " + str(error)


def animations(material):
    if material is None:
        raise ValueError("Choose a render material")
    if gtasa_data.has(material, ("surface",)):
        raise ValueError("Collision surface materials cannot have UV animations")
    values = gtasa_data.get(material, ("uvAnimations",), [])
    shape_check(values)
    return copy.deepcopy(values)


def check_export(objects):
    materials = {material for obj in objects if obj.type == "MESH"
                 for material in asset_users.materials(obj)}
    for material in sorted(materials, key=lambda item: item.name):
        if not gtasa_data.has(material, ("uvAnimations",)):
            continue
        for index, entry in enumerate(animations(material)):
            error = playback_error(entry)
            if error:
                raise ValueError("%s UV animation #%d: %s" % (material.name, index, error))


def store(material, values):
    shape_check(values)
    slots = [entry.get("slot", index) for index, entry in enumerate(values)]
    if len(set(slots)) != len(slots):
        raise ValueError("A material plays one UV animation per slot; choose distinct slots")
    if any(len(entry["name"].encode("utf-8")) > 31 or '\0' in entry["name"] for entry in values):
        raise ValueError("UV animation names hold at most 31 UTF-8 bytes without NUL characters")
    for entry in values:
        numbers = [entry["duration"]] if "duration" in entry else []
        for item in entry.get("keys", []):
            numbers.extend([item["time"], *item["uv"]])
        if any(abs(number) > FLOAT_MAX for number in numbers):
            raise ValueError("UV animation values must fit finite 32-bit floats")
    gtasa_data.put(material, ("uvAnimations",), values)


def metadata(material, action, index=-1, entry=None):
    values = animations(material)
    old_slots = {id(value): value.get("slot", i) for i, value in enumerate(values)}
    if action in ("ADD", "EDIT"):
        if type(entry) is not dict or set(entry) - {"name", "slot", "duration", "interpolation"}:
            raise ValueError("Edit name, optional slot and duration; edit keys separately")
        upgrade_setup.check(entry, schema.definition("uvAnimation"), "UV animation")
    if action == "ADD":
        values.append(copy.deepcopy(entry))
    else:
        if not 0 <= index < len(values):
            raise ValueError("The UV animation no longer exists")
        if action == "EDIT":
            replacement = copy.deepcopy(entry)
            if "keys" in values[index]:
                replacement["keys"] = values[index]["keys"]
            values[index] = replacement
        elif action == "REMOVE":
            values.pop(index)
        elif action in ("UP", "DOWN"):
            other = index + (-1 if action == "UP" else 1)
            if not 0 <= other < len(values):
                raise ValueError("The animation is already at the end of the list")
            values[index], values[other] = values[other], values[index]
        else:
            raise ValueError("Unknown UV animation action")
    if action in ("UP", "DOWN", "REMOVE"):
        for i, value in enumerate(values):
            if "slot" not in value and old_slots[id(value)] != i:
                value["slot"] = old_slots[id(value)]
    store(material, values)


def key(material, animation, action, index=-1, entry=None):
    values = animations(material)
    if not 0 <= animation < len(values):
        raise ValueError("The UV animation no longer exists")
    target = values[animation]
    keys = target.get("keys", [])
    rule = schema.properties(schema.definition("uvAnimation"))["keys"]
    if action == "CLEAR":
        target.pop("keys", None)
    elif action == "IDENTITY":
        if keys:
            raise ValueError("Clear existing keys before creating an identity loop")
        identity = LINEAR_IDENTITY if target.get("interpolation") == "linear" else IDENTITY
        target["keys"] = [{"time": 0., "uv": list(identity)}, {"time": 1., "uv": list(identity)}]
    else:
        if action in ("ADD", "EDIT"):
            upgrade_setup.check(entry, rule["items"], "UV key")
        if action == "ADD":
            insertion = index if index >= 0 else len(keys)
            if not 0 <= insertion <= len(keys):
                raise ValueError("The key insertion position no longer exists")
            keys.insert(insertion, copy.deepcopy(entry))
        else:
            if not 0 <= index < len(keys):
                raise ValueError("The UV key no longer exists")
            if action == "EDIT":
                keys[index] = copy.deepcopy(entry)
            elif action == "REMOVE":
                if len(keys) == 1:
                    raise ValueError("Use Clear Keys to restore a name-only placeholder")
                keys.pop(index)
            else:
                raise ValueError("Unknown UV key action")
        if any(a["time"] > b["time"] for a, b in zip(keys, keys[1:])):
            raise ValueError("Keep keys in time order; equal times retain their stored order")
        target["keys"] = keys
    store(material, values)
