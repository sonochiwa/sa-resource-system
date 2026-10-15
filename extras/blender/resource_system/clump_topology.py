"""Keep source skeletons while rebuilding supported edited geometry."""

import base64
import copy
from contextlib import contextmanager
import hashlib
import json
import os
import struct
import tempfile

import bpy
import numpy as np

from . import clump_positions
from . import glb_file
from . import shared_faces
from . import skin_affine
from . import skin_rebuild
from . import topology_streams as streams
from . import vertex_identity
from . import rest_edit
from . import rig_transform


def weights(obj):
    return {"groups": [group.name for group in obj.vertex_groups],
            "vertices": [[[group.group, group.weight] for group in vertex.groups]
                         for vertex in obj.data.vertices]}


def structure_record(document, binary):
    result = copy.deepcopy(document)
    for skin in result.get("skins", []):
        index = skin.get("inverseBindMatrices")
        if index is not None:
            values = shared_faces._rows(document, binary, index)
            skin["inverseBindMatrices"] = [value.hex() for value in values] if values else None
    for key in ("accessors", "bufferViews", "buffers"):
        result.pop(key, None)
    for mesh in result.get("meshes", []):
        for item in mesh["primitives"]:
            for key in ("attributes", "indices"):
                item.pop(key, None)
    for scene in result.get("scenes", []):
        scene.get("extras", {}).pop("_rs_clump_source", None)
        if not scene.get("extras"):
            scene.pop("extras", None)
    return result


def structure(document, binary):
    return hashlib.sha256(json.dumps(structure_record(document, binary), sort_keys=True).encode()).hexdigest()


@contextmanager
def tagged(obj, ids=None):
    if streams.TAG in obj.data.attributes:
        raise ValueError("Reserved topology export attribute already exists")
    original = obj.data
    mesh = original.copy()
    try:
        attribute = mesh.attributes.new(streams.TAG, "FLOAT", "POINT")
        attribute.data.foreach_set("value", ids if ids is not None else range(len(mesh.vertices)))
        obj.data = mesh
        yield
    finally:
        obj.data = original
        bpy.data.meshes.remove(mesh)


def supported(document):
    nodes = [node for node in document.get("nodes", []) if "mesh" in node]
    item = streams.primitive(document)
    return (len(nodes) == 1 and "skin" in nodes[0] and len(document.get("skins", [])) == 1
            and not document.get("animations") and item is not None and streams.layout(document, item))


def note(scene, source, source_binary, record, path, export):
    if record is None or record.get("skin") is None or not supported(source):
        return None
    obj = scene.objects[record["owner"]]
    if streams.TAG in obj.data.attributes:
        return None
    with tagged(obj):
        result, _ = export(path)
    if "FINISHED" not in result:
        return None
    document, binary = glb_file.read(path)
    item = streams.primitive(document)
    if item is None or streams.TAG not in item["attributes"] or not supported(document):
        return None
    ids = streams.identities(shared_faces._rows(document, binary, item["attributes"][streams.TAG]),
                             len(record["positions"]))
    if ids is None:
        return None
    rows = streams.captured(document, binary, item, ids, len(record["positions"]))
    reverse = streams.orientation(document, binary, item, ids, record, source, source_binary,
                                  streams.primitive(source))
    if rows is None or reverse is None or not vertex_identity.capture(obj, record):
        return None
    return {"structure": structure(document, binary), "weights": weights(obj),
            "rows": rows, "reverse": reverse, "rig_structure": structure_record(document, binary),
            "geometry": skin_rebuild.geometry(obj)}


def unchanged_vertices(scene, record, saved):
    obj = scene.objects.get(record["owner"])
    if (obj is None or obj.data.shape_keys or obj.constraints or
            clump_positions.modifiers(obj) != record["modifiers"]):
        return None
    current = weights(obj)
    if "identity" in record:
        ids = vertex_identity.read(obj, record)
        if ids is None:
            return None
        expected = {"groups": saved["weights"]["groups"],
                    "vertices": [saved["weights"]["vertices"][index] for index in ids]}
    elif (len(obj.data.vertices) != len(record["positions"]) or
          not np.array_equal([list(vertex.co) for vertex in obj.data.vertices], record["positions"])):
        return None
    else:
        expected = saved["weights"]
    if current != expected:
        return None
    return obj


def structure_matches(path, document, binary, topology, export, rig):
    if rig is None:
        return structure(document, binary) == topology["structure"]
    with rest_edit.baseline(rig), tagged(rig["owner"]):
        result, _ = export(path)
    if "FINISHED" not in result:
        return False
    baseline, payload = glb_file.read(path)
    return rest_edit.matches(structure_record(baseline, payload), topology.get("rig_structure"))


def restore(path, scene, saved, export, rig=None):
    record, topology = saved.get("positions"), saved.get("topology")
    if record is None or topology is None or export is None:
        return False
    obj = unchanged_vertices(scene, record, topology)
    rebuild = obj is None or rig is not None
    if rebuild:
        obj = skin_affine.owner(scene, record)
    if obj is None:
        return False
    from . import clump_source
    reference = scene.get(clump_source.SOURCE)
    descriptor, temporary = tempfile.mkstemp(suffix=".glb", dir=os.path.dirname(str(path)))
    os.close(descriptor)
    try:
        if clump_source.SOURCE in scene:
            del scene[clump_source.SOURCE]
        ids = (list(range(len(obj.data.vertices))) if rebuild else
               vertex_identity.read(obj, record) if "identity" in record else None)
        positions = ({index: list(vertex.co) for index, vertex in zip(ids, obj.data.vertices)}
                     if ids is not None and not rebuild else None)
        with tagged(obj, ids):
            result, _ = export(temporary)
        if "FINISHED" not in result:
            return False
        document, binary = glb_file.read(temporary)
        if not supported(document) or not structure_matches(temporary, document, binary, topology, export, rig):
            return False
        raw = base64.b64decode(saved["source"], validate=True)
        if hashlib.sha256(raw).hexdigest() != saved["source_hash"]:
            raise ValueError("Stored model source is corrupt; reimport the original")
        length = struct.unpack_from("<I", raw, 12)[0]
        source = json.loads(raw[20:20 + length],
                            parse_int=lambda value: -0.0 if value == "-0" else int(value))
        source_binary = bytearray(raw[28 + length:])
        if rig is not None:
            record = rig_transform.apply(source, source_binary, record, rig["bones"], rig["current"])
            if record is None:
                return False
        merged = (skin_rebuild.merge(source, source_binary, document, binary, obj, record, topology)
                  if rebuild else streams.merge(source, source_binary, document, binary,
                                                 record, topology, positions, ids))
        if merged is None:
            return False
        streams.write(source, source_binary, merged)
        if rebuild:
            skin_rebuild.used_joints(source, obj)
        glb_file.write(path, source, source_binary)
        return True
    finally:
        if reference is not None:
            scene[clump_source.SOURCE] = reference
        if os.path.exists(temporary):
            os.remove(temporary)
