"""Read mesh index plans from the add-on's actual temporary export."""

import math
import struct
import tempfile
import uuid
from pathlib import Path

import bpy

from . import clothing_view, game_view, glb_file, gtasa_data, io_ops, settings

MARKER = "_rs_mesh_metadata_owner"


def rows(document, binary, index):
    accessor = document["accessors"][index]
    formats = {5121: "B", 5123: "H", 5126: "f"}
    if accessor.get("type") != "VEC4" or accessor.get("componentType") not in formats or "sparse" in accessor:
        raise ValueError("The exported skin needs ordinary four-component joint/weight accessors")
    view = document["bufferViews"][accessor["bufferView"]]
    code = "<" + formats[accessor["componentType"]] * 4
    size = struct.calcsize(code)
    start = view.get("byteOffset", 0) + accessor.get("byteOffset", 0)
    stride = view.get("byteStride", size)
    return [struct.unpack_from(code, binary, start + row * stride) for row in range(accessor["count"])]


def describe(document, binary, mesh_index):
    mesh = document["meshes"][mesh_index]
    skins = {node["skin"] for node in document.get("nodes", [])
             if node.get("mesh") == mesh_index and "skin" in node}
    counts = {len(document["skins"][index]["joints"]) for index in skins}
    labels = [[document["nodes"][joint].get("name", "joint") + " (GTA id " +
               str(document["nodes"][joint].get("extras", {}).get("gtasa", {}).get("boneId", "unset")) + ")"
               for joint in document["skins"][index]["joints"]] for index in sorted(skins)]
    if len(counts) > 1:
        raise ValueError("Shared mesh users export incompatible skin joint lists; make the mesh single-user")
    if labels and any(value != labels[0] for value in labels[1:]):
        raise ValueError("Shared mesh users export different joints; make the mesh single-user")
    used = set()
    for primitive in mesh["primitives"]:
        attributes = primitive["attributes"]
        if "JOINTS_0" not in attributes and "WEIGHTS_0" not in attributes:
            continue
        if not skins or "JOINTS_0" not in attributes or "WEIGHTS_0" not in attributes:
            raise ValueError("The exported mesh has incomplete skin data")
        joints = rows(document, binary, attributes["JOINTS_0"])
        weights = rows(document, binary, attributes["WEIGHTS_0"])
        if len(joints) != len(weights):
            raise ValueError("The exported skin joint/weight row counts differ")
        for indices, values in zip(joints, weights):
            if any(not math.isfinite(weight) or weight < 0 for weight in values):
                raise ValueError("The exported skin contains invalid weights")
            used.update(index for index, weight in zip(indices, values) if weight > 0)
    count = next(iter(counts), 0)
    if any(index >= count for index in used):
        raise ValueError("The exported weights name a joint outside the skin")
    return {"primitive_count": len(mesh["primitives"]), "joint_count": count, "used": sorted(used),
            "joint_names": labels[0] if labels else []}


def snapshot(context, mesh):
    category = context.window_manager.gtasa_category
    if category == "NONE":
        raise ValueError("Choose the resource folder before deriving mesh metadata")
    previous = gtasa_data.as_plain(mesh[MARKER]) if MARKER in mesh else None
    present = MARKER in mesh
    token = uuid.uuid4().hex
    clothing_mode = clothing_view.suspend(context)
    shown = game_view.suspend(context)
    try:
        mesh[MARKER] = token
        options, _ = settings.supported(bpy.ops.export_scene.gltf, settings.EXPORT_OPTIONS)
        with tempfile.TemporaryDirectory(prefix="rs_mesh_plan_") as folder:
            path = str(Path(folder) / "probe.glb")
            result, _ = io_ops.write_export(context, path, category, options)
            if "FINISHED" not in result:
                raise ValueError("The temporary mesh export did not finish")
            document, binary = glb_file.read(path)
            plans = [describe(document, binary, index) for index, item in enumerate(document.get("meshes", []))
                     if item.get("extras", {}).get(MARKER) == token]
            if not plans:
                raise ValueError("The selected mesh is not part of this resource's export")
            if any(plan != plans[0] for plan in plans[1:]):
                raise ValueError("Shared mesh users export different index plans; make the mesh single-user")
            return plans[0]
    finally:
        if present:
            mesh[MARKER] = previous
        elif MARKER in mesh:
            del mesh[MARKER]
        game_view.resume(context, shown)
        clothing_view.resume(context, clothing_mode)
