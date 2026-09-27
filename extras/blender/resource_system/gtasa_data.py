# Reading and writing the "gtasa" custom property, which the glTF exporter
# writes as extras.gtasa. Objects (nodes), meshes and materials are the
# owners; a path is a tuple of keys below "gtasa".

import bpy

KEY = "gtasa"

OWNERS = ("object", "mesh", "material")

# The schema definition of each owner's gtasa object.
DEFINITIONS = {"object": "node", "mesh": "mesh", "material": "material"}


def owner(kind, context=None):
    """The datablock the panel edits: the active object, its mesh data or its
    active material; None when there is none."""
    context = context or bpy.context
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
