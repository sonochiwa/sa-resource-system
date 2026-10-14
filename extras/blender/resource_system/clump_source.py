"""Keep source clump data only when the complete exported scene is unchanged."""

import base64
import hashlib
import json
import os
import tempfile
from pathlib import Path

import bpy

from . import glb_file

SOURCE = "_rs_clump_source"


def signature(path):
    document, binary = glb_file.read(path)
    for scene in document.get("scenes", []):
        extras = scene.get("extras", {})
        extras.pop(SOURCE, None)
        if not extras:
            scene.pop("extras", None)
    encoded = json.dumps(document, sort_keys=True, separators=(",", ":")).encode()
    return hashlib.sha256(encoded + binary).hexdigest()


def note(path, scene, export, was_empty):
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
    finally:
        if os.path.exists(temporary):
            os.remove(temporary)
    text = bpy.data.texts.new("Resource System clump source")
    text.from_string(json.dumps(saved))
    scene[SOURCE] = text.name
    return True


def restore(path, scene):
    text = bpy.data.texts.get(scene.get(SOURCE, ""))
    if text is not None:
        saved = json.loads(text.as_string())
        if signature(path) == saved["signature"]:
            raw = base64.b64decode(saved["source"], validate=True)
            if hashlib.sha256(raw).hexdigest() != saved["source_hash"]:
                raise ValueError("Stored cutscene source is corrupt; reimport the original")
            Path(path).write_bytes(raw)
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
