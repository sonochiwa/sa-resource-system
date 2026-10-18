"""Keep the editor's category per scene, without exporting editor state."""

import bpy

from . import glb_file
from . import schema

KEY = "_rs_asset_category"
FOLDERS = ("NONE",) + tuple(folder for folder, _ in schema.CATEGORIES)


def get(_owner):
    scene = bpy.context.scene
    value = scene.get(KEY, "NONE") if scene is not None else "NONE"
    return FOLDERS.index(value) if value in FOLDERS else 0


def set(_owner, value):
    scene = bpy.context.scene
    if scene is not None:
        scene[KEY] = FOLDERS[value]


def clean_export(path):
    document, binary = glb_file.read(path)
    changed = False
    for scene in document.get("scenes", []):
        extras = scene.get("extras", {})
        if KEY in extras:
            del extras[KEY]
            changed = True
    if changed:
        glb_file.write(path, document, binary)
