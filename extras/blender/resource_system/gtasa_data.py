# Reading and writing the "gtasa" custom property, which the glTF exporter
# writes as extras.gtasa. Objects (nodes), meshes and materials are the
# owners, and the root object for the asset data of each asset type; a path
# is a tuple of keys below "gtasa".

import ast

import bpy

from . import schema

KEY = "gtasa"

# The owner kinds of the asset data, one per type: "asset_vehicle", ...
ASSET_PREFIX = "asset_"

OWNERS = ("object", "mesh", "material") + tuple(ASSET_PREFIX + t for t in schema.ASSET_TYPES)

# The schema definition of each owner's gtasa object.
DEFINITIONS = {"object": "nodeKeys", "mesh": "mesh", "material": "material"}


def definition(kind):
    """The schema node an owner kind edits: a definition, or the asset keys
    of a type for the asset kinds."""
    if kind.startswith(ASSET_PREFIX):
        return schema.asset_definition(kind[len(ASSET_PREFIX):])
    return schema.definition(DEFINITIONS[kind])


def root_object(context=None):
    """The object with role root, which carries the asset data: the active
    object when it has the role, else the first of the scene; None
    without one."""
    context = context or bpy.context
    active = getattr(context, "object", None)
    if active is not None and get(active, ("role",)) == "root":
        return active
    for obj in context.scene.objects:
        if get(obj, ("role",)) == "root":
            return obj
    return None


def asset_type(context=None):
    """The asset type of the scene's root (format.md 3): from the category
    folder the scene's glb goes in, and in objects from the data; None
    without a root or a category."""
    context = context or bpy.context
    root = root_object(context)
    category = context.window_manager.gtasa_category
    if root is None or category == "NONE":
        return None
    return schema.asset_type(category, read(root) or {})


def owner(kind, context=None):
    """The datablock the panel edits: the active object, its mesh data or its
    active material, or the root object for the asset data; None when there
    is none."""
    context = context or bpy.context
    if kind.startswith(ASSET_PREFIX):
        return root_object(context)
    obj = getattr(context, "object", None) or context.view_layer.objects.active
    if obj is None:
        return None
    if kind == "object":
        return obj
    if kind == "mesh":
        return obj.data if obj.type == "MESH" else None
    return obj.active_material


def as_plain(value):
    """IDProperty groups and arrays as plain dicts and lists."""
    if hasattr(value, "to_dict"):
        return value.to_dict()
    if hasattr(value, "to_list"):
        return value.to_list()
    return value


def read(datablock):
    """The gtasa dict of a datablock as plain Python data, or None."""
    if datablock is None or KEY not in datablock.keys():
        return None
    value = as_plain(datablock[KEY])
    return value if isinstance(value, dict) else None


def write(datablock, data):
    datablock[KEY] = data
    if not bpy.app.background:
        for window in bpy.context.window_manager.windows:
            for area in window.screen.areas:
                if area.type == "VIEW_3D":
                    area.tag_redraw()


def get(datablock, path, fallback=None):
    node = read(datablock)
    for key in path:
        if not isinstance(node, dict) or key not in node:
            return fallback
        node = node[key]
    return node


def has(datablock, path):
    marker = object()
    return get(datablock, path, marker) is not marker


def put(datablock, path, value):
    """Sets the value at path, creating gtasa and parent objects."""
    data = read(datablock) or {}
    node = data
    for key in path[:-1]:
        if not isinstance(node.get(key), dict):
            node[key] = {}
        node = node[key]
    node[path[-1]] = value
    write(datablock, data)
    return data


def remove(datablock, path):
    data = read(datablock)
    if data is None:
        return
    node = data
    for key in path[:-1]:
        node = node.get(key)
        if not isinstance(node, dict):
            return
    node.pop(path[-1], None)
    write(datablock, data)


def _extras_owners():
    """Every datablock and bone the glTF importer gives extras."""
    for collection in (bpy.data.objects, bpy.data.meshes, bpy.data.materials,
                       bpy.data.scenes, bpy.data.cameras, bpy.data.lights):
        yield from collection
    for armature in bpy.data.armatures:
        yield from armature.bones
    for obj in bpy.data.objects:
        if obj.pose is not None:
            yield from obj.pose.bones


def repair_words():
    """Blender holds signed 32-bit integers, so the glTF importer keeps gtasa
    data with an unsigned value from 2^31 up (inverse bind matrix pad words)
    as the text of the whole object. Turns each such text back into data,
    those values as the signed integers of the same bits (schema.to_blender),
    which the export turns back. Returns the counts repaired and left as
    text."""
    repaired = failed = 0
    for owner in _extras_owners():
        text = owner.get(KEY)
        if not isinstance(text, str):
            continue
        try:
            owner[KEY] = schema.to_blender(ast.literal_eval(text))
            repaired += 1
        except (ValueError, SyntaxError, TypeError, OverflowError):
            failed += 1
    return repaired, failed


def update(datablock, path, change):
    """Calls change(dict) on the object at path (created when missing) and
    writes the result back."""
    data = read(datablock) or {}
    node = data
    for key in path:
        if not isinstance(node.get(key), dict):
            node[key] = {}
        node = node[key]
    change(node)
    write(datablock, data)
