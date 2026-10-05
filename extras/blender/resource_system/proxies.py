# Property groups generated from the schema that edit the gtasa custom
# property of the active object, its mesh and its active material, and the
# asset data on the root object, one group per asset type. They hold no data
# of their own: every get and set goes to the custom property, so what the
# panel shows is exactly what the glTF exporter writes. They live on the
# window manager, which the exporter never reads.
#
#   wm = bpy.context.window_manager
#   wm.gtasa_object.role = "door"; wm.gtasa_object.side = "rr"
#   wm.gtasa_material.paint = "primary"
#   wm.gtasa_asset_vehicle.handling.mass = 1400.0

import re

import bpy

from . import gtasa_data
from . import schema

UNSET = "__unset__"
# Blender's IntProperty holds a signed 32-bit value.
INT_MIN = -2 ** 31
INT_MAX = 2 ** 31 - 1

# Keys the property group base class already uses.
RENAMED = {"name": "name_"}

_classes = []


def identifier(key):
    return RENAMED.get(key, key)


def _owner_values(kind, path):
    value = gtasa_data.get(gtasa_data.owner(kind), path)
    return value if isinstance(value, dict) else {}


def _setter(kind, path, definition, key, convert=lambda v: v):
    def store(self, value):
        datablock = gtasa_data.owner(kind)
        if datablock is None:
            return

        def change(node):
            if value is None:
                node.pop(key, None)
            else:
                node[key] = convert(value)
            schema.apply_rules(definition, node, key)

        gtasa_data.update(datablock, path, change)
    return store


def _enum_property(kind, path, definition, key, node):
    values = schema.enum_values(node)
    items = [(UNSET, "—", "Not set", 0)]
    for number, value in enumerate(values, 1):
        items.append((str(value), str(value), "", number))
    lookup = {v: i + 1 for i, v in enumerate(values)}
    store = _setter(kind, path, definition, key)

    def get(self):
        return lookup.get(_owner_values(kind, path).get(key), 0)

    def set_(self, number):
        store(self, values[number - 1] if number > 0 else None)

    return bpy.props.EnumProperty(name=key, description=node.get("description", ""),
                                  items=items, get=get, set=set_)


def _flags_property(kind, path, definition, key, node):
    values = schema.enum_values(schema.resolve(node["items"]))
    items = [(v, v, "", 1 << i) for i, v in enumerate(values)]
    store = _setter(kind, path, definition, key)

    def get(self):
        present = _owner_values(kind, path).get(key) or []
        return sum(1 << i for i, v in enumerate(values) if v in present)

    def set_(self, mask):
        chosen = [v for i, v in enumerate(values) if mask & (1 << i)]
        store(self, chosen or None)

    return bpy.props.EnumProperty(name=key, description=node.get("description", ""),
                                  items=items, options={"ENUM_FLAG"}, get=get, set=set_)


def _limits(node, integer):
    # An unsigned 32-bit value from 2^31 up is held as the signed integer of
    # the same bits (schema.to_blender), so such a key takes every int.
    if integer and schema.is_uint32(node):
        return {"min": INT_MIN, "max": INT_MAX}
    limits = {}
    if "minimum" in node:
        limits["min"] = node["minimum"]
    elif "exclusiveMinimum" in node:
        limits["min"] = node["exclusiveMinimum"]
    if "maximum" in node:
        limits["max"] = node["maximum"]
    # A limit past the signed 32-bit range would fail to register.
    if integer:
        limits = {k: max(INT_MIN, min(INT_MAX, v)) for k, v in limits.items()}
    return limits


def _uint32_note(node, description):
    if not schema.is_uint32(node):
        return description
    return (description + " Values from 2147483648 up show as negative numbers with the "
            "same 32 bits, which the export writes back.")


def _scalar_property(kind, path, definition, key, node, value_kind):
    description = node.get("description", "")
    fallback = schema.default_value(node)
    # The schema states defaults in prose; show the unset key as the loader
    # reads it. A default that depends on the model type ("Default 15 for
    # vehicles") is left to the schema's range.
    stated = re.search(r"\bDefault (-?\d+)\b(?! for)(?!\.\d)", description)
    if value_kind == "bool" and "Default true" in description:
        fallback = True
    elif value_kind == "int" and stated:
        fallback = int(stated.group(1))
    if value_kind == "bool":
        make, convert = bpy.props.BoolProperty, bool
    elif value_kind == "int":
        make = bpy.props.IntProperty

        def convert(value):
            return max(INT_MIN, min(INT_MAX, int(value)))
    elif value_kind == "float":
        make, convert = bpy.props.FloatProperty, float
    else:
        make, convert = bpy.props.StringProperty, str
    store = _setter(kind, path, definition, key, convert)

    def get(self):
        value = _owner_values(kind, path).get(key, fallback)
        try:
            return convert(value)
        except (TypeError, ValueError):
            return convert(fallback)

    def set_(self, value):
        store(self, None if value_kind == "string" and value == "" else value)

    extra = _limits(node, value_kind == "int") if value_kind in ("int", "float") else {}
    if value_kind == "string" and "maxLength" in node:
        extra["maxlen"] = node["maxLength"] + 1
    return make(name=key, description=_uint32_note(node, description), get=get, set=set_,
                **extra)


def _vector_property(kind, path, definition, key, node, integer):
    size = node["minItems"]
    store = _setter(kind, path, definition, key, list)
    items = schema.resolve(node.get("items", {}))

    def get(self):
        value = _owner_values(kind, path).get(key)
        if not isinstance(value, list) or len(value) != size:
            return [0] * size
        return [int(v) if integer else float(v) for v in value]

    def set_(self, value):
        store(self, [int(v) if integer else float(v) for v in value])

    make = bpy.props.IntVectorProperty if integer else bpy.props.FloatVectorProperty
    extra = _limits(items, integer)
    return make(name=key, description=_uint32_note(node, node.get("description", "")),
                size=size, get=get, set=set_, **extra)


def _lines_property(kind, path, definition, key, node):
    store = _setter(kind, path, definition, key)

    def get(self):
        value = _owner_values(kind, path).get(key)
        return "|".join(value) if isinstance(value, list) else ""

    def set_(self, text):
        store(self, text.split("|") if text else None)

    return bpy.props.StringProperty(
        name=key, description=node.get("description", "") + " Lines are separated by |.",
        get=get, set=set_)


def _intlists_property(kind, path, definition, key, node):
    """A list of integer lists (vehicle colour combinations) as text: lists
    separated by commas, numbers by spaces."""
    store = _setter(kind, path, definition, key)

    def get(self):
        value = _owner_values(kind, path).get(key)
        if not isinstance(value, list):
            return ""
        return ", ".join(" ".join(str(v) for v in item) for item in value
                         if isinstance(item, list))

    def set_(self, text):
        try:
            lists = [[int(v) for v in part.split()] for part in text.split(",") if part.strip()]
        except ValueError:
            return
        store(self, lists or None)

    return bpy.props.StringProperty(
        name=key, description=node.get("description", "") +
        " Lists are separated by commas, numbers by spaces.", get=get, set=set_)


def _variants(node):
    """Subtype definitions selected by a const property (effect type)."""
    found = {}
    for rule in schema.resolve(node).get("allOf", []):
        condition = rule.get("if", {}).get("properties", {})
        then = rule.get("then", {})
        if len(condition) == 1 and "$ref" in then:
            key, test = next(iter(condition.items()))
            if "const" in test:
                found[test["const"]] = then
    return found


def build_group(kind, path, node):
    """Creates and returns the property group class for the schema object
    at `path` of an owner's gtasa data."""
    definition = schema.resolve(node)
    annotations = {}
    for key, child in schema.properties(definition).items():
        child = schema.flatten(child)
        child_kind = schema.kind(child)
        name = identifier(key)
        if child_kind == "enum":
            annotations[name] = _enum_property(kind, path, definition, key, child)
        elif child_kind == "flags":
            annotations[name] = _flags_property(kind, path, definition, key, child)
        elif child_kind in ("bool", "int", "float", "string"):
            annotations[name] = _scalar_property(kind, path, definition, key, child, child_kind)
        elif child_kind in ("vector", "intvector"):
            annotations[name] = _vector_property(kind, path, definition, key, child,
                                                 child_kind == "intvector")
        elif child_kind == "lines":
            annotations[name] = _lines_property(kind, path, definition, key, child)
        elif child_kind == "intlists":
            annotations[name] = _intlists_property(kind, path, definition, key, child)
        elif child_kind == "object":
            sub = build_group(kind, path + (key,), child)
            annotations[name] = bpy.props.PointerProperty(type=sub)
    for value, variant in _variants(definition).items():
        sub = build_group(kind, path, variant)
        annotations["variant_" + value] = bpy.props.PointerProperty(type=sub)
    suffix = "_".join((kind,) + path) if path else kind
    cls = type("GTASA_PG_" + suffix.replace(".", "_") + "_%d" % len(_classes),
               (bpy.types.PropertyGroup,), {"__annotations__": annotations})
    cls.gtasa_kind = kind
    cls.gtasa_path = path
    cls.gtasa_schema = definition
    _classes.append(cls)
    return cls


def register():
    roots = {}
    for kind in gtasa_data.OWNERS:
        roots[kind] = build_group(kind, (), gtasa_data.definition(kind))
    for cls in _classes:
        bpy.utils.register_class(cls)
    for kind, cls in roots.items():
        setattr(bpy.types.WindowManager, "gtasa_" + kind, bpy.props.PointerProperty(type=cls))


def unregister():
    for kind in gtasa_data.OWNERS:
        delattr(bpy.types.WindowManager, "gtasa_" + kind)
    for cls in reversed(_classes):
        bpy.utils.unregister_class(cls)
    _classes.clear()
