"""Keep checked source model data across unchanged and position-only exports."""

import base64
import hashlib
import json
import os
import tempfile
from pathlib import Path

import bpy

from . import glb_file
from . import clump_positions
from . import clump_topology
from . import model_metadata
from . import rigid_positions
from . import rest_guard
from . import rest_edit

SOURCE = "_rs_clump_source"


def source_bytes(saved):
    value = saved["source"]
    return base64.b64decode("".join(value) if isinstance(value, list) else value, validate=True)


def source_text(saved):
    saved = dict(saved)
    value = saved["source"]
    if isinstance(value, str):
        saved["source"] = [value[index:index + 4096] for index in range(0, len(value), 4096)]
    return json.dumps(saved, indent=2)


def signature(path):
    document, binary = glb_file.read(path)
    for scene in document.get("scenes", []):
        extras = scene.get("extras", {})
        extras.pop(SOURCE, None)
        if not extras:
            scene.pop("extras", None)
    encoded = json.dumps(document, sort_keys=True, separators=(",", ":")).encode()
    return hashlib.sha256(encoded + binary).hexdigest()


def note(path, scene, export, was_empty, records=()):
    if not was_empty or SOURCE in scene:
        scene[SOURCE] = ""
        return False
    descriptor, temporary = tempfile.mkstemp(suffix=".glb", prefix="rs_clump_")
    os.close(descriptor)
    try:
        result, _ = export(temporary)
        if "FINISHED" not in result:
            return False
        raw = Path(path).read_bytes()
        saved = {"signature": signature(temporary),
                 "source": base64.b64encode(raw).decode(),
                 "source_hash": hashlib.sha256(raw).hexdigest()}
        document, binary = glb_file.read(path)
        metadata = model_metadata.note(scene, document)
        if metadata is not None:
            saved["metadata"] = metadata
        positions = clump_positions.note(scene, document, records)
        rest = rest_guard.note(scene, document, binary, positions)
        if rest is not None:
            saved["rest_rig"] = rest
        rig = rest_edit.note(scene, positions)
        if rig is not None:
            saved["rig_edit"] = rig
        if positions is not None:
            saved["positions"] = positions
            saved["position_signature"] = clump_positions.signature(temporary)
            topology = clump_topology.note(scene, document, binary, positions, temporary, export)
            if topology is not None:
                saved["topology"] = topology
        rigid = rigid_positions.note(scene, document, binary)
        if rigid is not None:
            saved["rigid_positions"] = rigid
    finally:
        if os.path.exists(temporary):
            os.remove(temporary)
    text = bpy.data.texts.new("Resource System clump source")
    text.from_string(source_text(saved))
    scene[SOURCE] = text.name
    return True


def restore(path, scene, export=None):
    text = bpy.data.texts.get(scene.get(SOURCE, ""))
    if text is not None:
        saved = json.loads(text.as_string())
        if rest_edit.changed(scene, saved):
            rig = rest_edit.eligible(scene, saved)
            if rig is not None and clump_topology.restore(path, scene, saved, export, rig):
                return True
            raise ValueError("Cannot preserve this edited rest skeleton; keep bone names, "
                             "parents and other resource data unchanged and use supported skin streams")
        rest_guard.check(scene, saved)
        if signature(path) == saved["signature"]:
            raw = source_bytes(saved)
            if hashlib.sha256(raw).hexdigest() != saved["source_hash"]:
                raise ValueError("Stored model source is corrupt; reimport the original")
            Path(path).write_bytes(raw)
            return True
        if (model_metadata.restore(path, scene, saved, export) or
                clump_positions.restore(path, scene, saved, export) or
                rigid_positions.restore(path, scene, saved, export) or
                clump_topology.restore(path, scene, saved, export)):
            return True
    document, binary = glb_file.read(path)
    for item in document.get("scenes", []):
        item.get("extras", {}).pop(SOURCE, None)
    glb_file.write(path, document, binary)
    return False


def original_export(path, scene):
    text = bpy.data.texts.get(scene.get(SOURCE, ""))
    return (text is not None and hashlib.sha256(Path(path).read_bytes()).hexdigest() ==
            json.loads(text.as_string()).get("source_hash"))
