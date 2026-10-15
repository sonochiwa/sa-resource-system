"""Retain source model streams for checked draw-distance and position edits."""

import base64
import copy
import hashlib
import os
import tempfile

from . import glb_file
from . import clump_positions
from . import clump_topology
from . import gtasa_data
from . import ped_parts


def note(scene, document):
    roots = [obj for obj in ped_parts.export_objects(scene)
             if gtasa_data.get(obj, ("role",)) == "root"]
    nodes = [(index, node) for index, node in enumerate(document.get("nodes", []))
             if node.get("extras", {}).get("gtasa", {}).get("role") == "root"]
    if len(roots) != 1 or len(nodes) != 1:
        return None
    data = gtasa_data.read(roots[0])
    if "drawDistance" not in data or "drawDistance" not in nodes[0][1]["extras"]["gtasa"]:
        return None
    return {"owner": roots[0].name, "node": nodes[0][0], "data": data}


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
            raw = base64.b64decode(saved["source"], validate=True)
            if hashlib.sha256(raw).hexdigest() != saved["source_hash"]:
                raise ValueError("Stored model source is corrupt; reimport the original")
            with open(temporary, "wb") as file:
                file.write(raw)
        elif not (clump_positions.restore(temporary, scene, saved, export) or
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
    if current is None or "drawDistance" not in current:
        return False
    compared = copy.deepcopy(current)
    compared["drawDistance"] = record["data"]["drawDistance"]
    if compared != record["data"] or current == record["data"]:
        return False
    retained = retained_data(path, scene, obj, record, saved, export)
    if retained is None:
        return False
    document, binary = retained
    document["nodes"][record["node"]]["extras"]["gtasa"]["drawDistance"] = current["drawDistance"]
    glb_file.write(path, document, binary)
    return True
