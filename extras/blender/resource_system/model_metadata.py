"""Retain source streams for checked identity, distance and wheel edits."""

import copy
import hashlib
import os
import tempfile

from . import glb_file
from . import clump_positions
from . import clump_topology
from . import gtasa_data
from . import ped_parts
from . import rigid_positions


def note(scene, document):
    roots = [obj for obj in ped_parts.export_objects(scene)
             if gtasa_data.get(obj, ("role",)) == "root"]
    nodes = [(index, node) for index, node in enumerate(document.get("nodes", []))
             if node.get("extras", {}).get("gtasa", {}).get("role") == "root"]
    if len(roots) != 1 or len(nodes) != 1:
        return None
    data = gtasa_data.read(roots[0])
    original = nodes[0][1]["extras"]["gtasa"]
    paths = []
    if "drawDistance" in data and "drawDistance" in original:
        paths.append(["drawDistance"])
    if "vehicleType" in data and "vehicleType" in original:
        paths.extend([["legacyId"], ["basedOn"]])
    if ("vehicleType" in data and "vehicleType" in original
            and isinstance(data.get("wheels"), dict)
            and isinstance(original.get("wheels"), dict)):
        paths.append(["wheels", "model"])
    if not paths:
        return None
    return {"owner": roots[0].name, "node": nodes[0][0], "data": data, "paths": paths}


def replace_path(target, source, path):
    for key in path[:-1]:
        target, source = target.get(key), source.get(key)
        if not isinstance(target, dict) or not isinstance(source, dict):
            return False
    key = path[-1]
    if key in source:
        target[key] = copy.deepcopy(source[key])
    else:
        target.pop(key, None)
    return True


def retained_data(path, scene, obj, record, saved, export):
    from . import clump_source
    current = gtasa_data.read(obj)
    reference = scene.get(clump_source.SOURCE)
    descriptor, temporary = tempfile.mkstemp(suffix=".glb", dir=os.path.dirname(str(path)))
    os.close(descriptor)
    try:
        if clump_source.SOURCE in scene:
            del scene[clump_source.SOURCE]
        gtasa_data.write(obj, record["data"])
        result, _ = export(temporary)
        if "FINISHED" not in result:
            return None
        if clump_source.signature(temporary) == saved["signature"]:
            raw = clump_source.source_bytes(saved)
            if hashlib.sha256(raw).hexdigest() != saved["source_hash"]:
                raise ValueError("Stored model source is corrupt; reimport the original")
            with open(temporary, "wb") as file:
                file.write(raw)
        elif not (clump_positions.restore(temporary, scene, saved, export) or
                  rigid_positions.restore(temporary, scene, saved, export) or
                  clump_topology.restore(temporary, scene, saved, export)):
            return None
        return glb_file.read(temporary)
    finally:
        gtasa_data.write(obj, current)
        if reference is not None:
            scene[clump_source.SOURCE] = reference
        if os.path.exists(temporary):
            os.remove(temporary)


def restore(path, scene, saved, export):
    record = saved.get("metadata")
    if record is None or export is None:
        return False
    obj = scene.objects.get(record["owner"])
    current = gtasa_data.read(obj)
    if current is None:
        return False
    paths = list(record.get("paths", [["drawDistance"]]))
    # Saved wheel-reference records also carry the original vehicle data.
    if "vehicleType" in current and "vehicleType" in record["data"]:
        for field in ("legacyId", "basedOn"):
            if [field] not in paths:
                paths.append([field])
    if ["drawDistance"] in paths and "drawDistance" not in current:
        return False
    compared = copy.deepcopy(current)
    if not all(replace_path(compared, record["data"], field) for field in paths):
        return False
    if compared != record["data"] or current == record["data"]:
        return False
    retained = retained_data(path, scene, obj, record, saved, export)
    if retained is None:
        return False
    document, binary = retained
    target = document["nodes"][record["node"]]["extras"]["gtasa"]
    for field in paths:
        if not replace_path(target, current, field):
            return False
    glb_file.write(path, document, binary)
    return True
