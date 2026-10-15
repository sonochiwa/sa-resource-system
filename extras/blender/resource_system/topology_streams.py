"""Rebuild edited triangles using checked original vertex identities."""

from collections import Counter
import struct

import numpy as np

from . import shared_faces
from . import geometry_storage

TAG = "_RS_TOPOLOGY_VERTEX"


def primitive(document):
    meshes = document.get("meshes", [])
    if len(meshes) != 1 or len(meshes[0]["primitives"]) != 1:
        return None
    result = meshes[0]["primitives"][0]
    return result if result.get("mode", 4) == 4 and not result.get("targets") else None


def rows(document, binary, item):
    result = {key: shared_faces._rows(document, binary, index)
              for key, index in item["attributes"].items()}
    if any(value is None for value in result.values()):
        return None
    return result


def layout(document, item):
    attributes = item["attributes"]
    if not {"POSITION", "NORMAL", "JOINTS_0", "WEIGHTS_0"}.issubset(attributes):
        return False
    count = document["accessors"][attributes["POSITION"]]["count"]
    for key in ("POSITION", "NORMAL", TAG):
        if key not in attributes:
            continue
        accessor = document["accessors"][attributes[key]]
        if (accessor["componentType"] != 5126 or
                accessor["type"] != ("SCALAR" if key == TAG else "VEC3")):
            return False
    return all(document["accessors"][index]["count"] == count for index in attributes.values())


def identities(values, count):
    result = [struct.unpack("<f", value)[0] for value in values]
    if any(not np.isfinite(value) or value != int(value) or not 0 <= value < count
           for value in result):
        return None
    return [int(value) for value in result]


def cycle(triangle):
    return min(tuple(triangle[i:] + triangle[:i]) for i in range(3))


def orientation(document, binary, item, ids, record, source, source_binary, original):
    indices = shared_faces._indices(document, binary, item, len(ids))
    original_indices = shared_faces._indices(source, source_binary, original,
                                             len(record["vertices"]))
    if indices is None or original_indices is None:
        return None
    mapped = [record["vertices"][ids[index]] for index in indices]
    expected = Counter(cycle(original_indices[i:i + 3]) for i in range(0, len(original_indices), 3))
    for reverse in (False, True):
        triangles = [mapped[i:i + 3] for i in range(0, len(mapped), 3)]
        if reverse:
            triangles = [triangle[::-1] for triangle in triangles]
        if Counter(cycle(triangle) for triangle in triangles) == expected:
            return reverse
    return None


def captured(document, binary, item, ids, count):
    attributes = rows(document, binary, item)
    if attributes is None:
        return None
    result = {key: [[] for _ in range(count)] for key in attributes if key != TAG}
    for key in result:
        for vertex, value in zip(ids, attributes[key]):
            encoded = value.hex()
            if encoded not in result[key][vertex]:
                result[key][vertex].append(encoded)
    return result


def moved_position(vertex, record, source, positions):
    delta = np.asarray(positions[vertex]) - record["positions"][vertex]
    delta = np.asarray(record["inverse"][vertex]) @ delta
    if not np.isfinite(delta).all():
        raise ValueError("Topology position edit contains a non-finite value")
    if not np.any(delta):
        return source
    position = np.asarray(struct.unpack("<3f", source)) + delta[[0, 2, 1]] * [1, 1, -1]
    return struct.pack("<3f", *position)


def converted(key, value, vertex, record, source, original, current, baseline, positions):
    origin = record["vertices"][vertex]
    if key == "POSITION" and positions is not None:
        return moved_position(vertex, record, source[origin], positions)
    if key in ("POSITION", "JOINTS_0", "WEIGHTS_0") or value.hex() in baseline[key][vertex]:
        return source[origin]
    if key == "NORMAL":
        x, y, z = struct.unpack("<3f", value)
        vector = np.asarray(record["inverse"][vertex]) @ np.asarray([x, -z, y])
        length = np.linalg.norm(vector)
        if not np.isfinite(vector).all() or not np.isfinite(length) or length == 0:
            raise ValueError("Topology normal has a zero or non-finite direction")
        vector /= length
        return struct.pack("<3f", vector[0], vector[2], -vector[1])
    if any(original.get(field) != current.get(field)
           for field in ("componentType", "type", "normalized")):
        return None
    return value


def prune(attributes, triangles, record, active):
    if active is None:
        return attributes, triangles
    removed = set(record["vertices"]) - {record["vertices"][index] for index in active}
    keep = [index for index in range(len(attributes["POSITION"])) if index not in removed]
    mapping = {index: target for target, index in enumerate(keep)}
    return ({key: [values[index] for index in keep] for key, values in attributes.items()},
            [[mapping[index] for index in triangle] for triangle in triangles])


def merge(source, source_binary, document, binary, record, saved, positions=None, active=None):
    original, item = primitive(source), primitive(document)
    if (original is None or item is None or
            not layout(source, original) or not layout(document, item)):
        return None
    previous, current = rows(source, source_binary, original), rows(document, binary, item)
    if (previous is None or current is None or TAG not in current or
            set(current) - {TAG} != set(saved["rows"]) or
            not set(previous).issubset(saved["rows"])):
        return None
    ids = identities(current[TAG], len(record["positions"]))
    if not ids or any(len(value) != len(ids) for value in current.values()):
        return None
    if active is not None and not set(ids).issubset(active):
        return None
    keys = list(previous)
    groups, mapping = {}, {}
    for index, vertex in enumerate(ids):
        values = []
        for key in keys:
            value = converted(key, current[key][index], vertex, record, previous[key],
                              source["accessors"][original["attributes"][key]],
                              document["accessors"][item["attributes"][key]], saved["rows"], positions)
            if value is None:
                return None
            values.append(value)
        groups.setdefault(record["vertices"][vertex], {}).setdefault(tuple(values), []).append(index)
    result = {key: list(value) for key, value in previous.items()}
    for origin, variants in groups.items():
        original_row = tuple(previous[key][origin] for key in keys)
        first = original_row if original_row in variants else next(iter(variants))
        for values, vertices in variants.items():
            target = origin if values == first else len(result[keys[0]])
            for key, value in zip(keys, values):
                if target == len(result[key]):
                    result[key].append(value)
                else:
                    result[key][target] = value
            mapping.update({vertex: target for vertex in vertices})
    indices = shared_faces._indices(document, binary, item, len(ids))
    if indices is None:
        return None
    triangles = [[mapping[index] for index in indices[i:i + 3]] for i in range(0, len(indices), 3)]
    if saved["reverse"]:
        triangles = [triangle[::-1] for triangle in triangles]
    return prune(result, triangles, record, active)


def write(document, binary, result):
    attributes, triangles = result
    item = primitive(document)
    indices = shared_faces._indices(document, binary, item,
                                     document["accessors"][item["attributes"]["POSITION"]]["count"])
    for key, values in attributes.items():
        index = item["attributes"][key]
        if values != shared_faces._rows(document, binary, index):
            added = shared_faces._add_accessor(document, binary, document["accessors"][index], values)
            index = geometry_storage.install(document, index, added)
            item["attributes"][key] = index
            accessor = document["accessors"][index]
            if "min" in accessor or "max" in accessor:
                formats = {5120: "b", 5121: "B", 5122: "h", 5123: "H", 5125: "I", 5126: "f"}
                code = formats[accessor["componentType"]]
                decoded = [struct.unpack("<" + code * (len(value) // struct.calcsize(code)), value)
                           for value in values]
                for name, bound in (("min", min), ("max", max)):
                    if name in accessor:
                        accessor[name] = [bound(row[axis] for row in decoded)
                                          for axis in range(len(decoded[0]))]
    if [index for triangle in triangles for index in triangle] != indices:
        added = shared_faces._add_indices(document, binary, triangles, len(attributes["POSITION"]))
        item["indices"] = geometry_storage.install(document, item.get("indices"), added)
    document["buffers"][0]["byteLength"] = len(binary)
    geometry_storage.compact(document, binary)
