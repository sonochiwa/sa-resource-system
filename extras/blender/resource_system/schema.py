# The extras.gtasa vocabulary, read from the schema file next to this module
# (the same gtasa-extras.schema.json that ResourceConverter embeds), so the
# panel's enums, ranges and required keys are the format's.

import json
import os

SCHEMA_FILE = os.path.join(os.path.dirname(__file__), "gtasa-extras.schema.json")

_schema = None


def schema():
    global _schema
    if _schema is None:
        with open(SCHEMA_FILE, encoding="utf-8") as f:
            _schema = json.load(f)
    return _schema


def resolve(node):
    """Follows a local $ref ("#/$defs/name") until a schema without one."""
    while isinstance(node, dict) and "$ref" in node:
        target = schema()
        for part in node["$ref"].lstrip("#/").split("/"):
            target = target[part]
        node = target
    return node


def flatten(node):
    """The referenced schema with the referring node's own keys (its
    description) laid over it."""
    if not isinstance(node, dict) or "$ref" not in node:
        return node
    merged = dict(resolve(node))
    merged.update({k: v for k, v in node.items() if k != "$ref"})
    return merged


def definition(name):
    return resolve({"$ref": "#/$defs/" + name})


def properties(node):
    return resolve(node).get("properties", {})


# The category folders of asset glbs, longer ones first (format.md 3), and
# the type each gives; below objects/ the data gives it.
CATEGORIES = (
    ("vehicles/upgrades", "upgrade"),
    ("cutscene/models", "clump"),
    ("clothes/models", "clothing"),
    ("vehicles", "vehicle"),
    ("weapons", "weapon"),
    ("objects", None),
    ("anims", "animationLibrary"),
    ("peds", "ped"),
)
ASSET_TYPES = ("vehicle", "upgrade", "ped", "clothing", "animationLibrary", "weapon", "object",
               "timedObject", "animatedObject", "clump")
OBJECT_TYPES = ("object", "timedObject", "animatedObject", "clump")


def category_of_path(path):
    """The category folder a glb file lies in: the nearest folder above it
    that is one, or None."""
    folders = path.replace("\\", "/").lower().split("/")[:-1]
    for end in range(len(folders), 0, -1):
        for category, _ in CATEGORIES:
            segments = category.split("/")
            if folders[max(0, end - len(segments)):end] == segments:
                return category
    return None


def asset_type(category, data):
    """The type the game gives an asset glb (format.md 3): its category's,
    and below objects/ the one the keys of its data name; None outside the
    category folders."""
    for folder, type_name in CATEGORIES:
        if folder == category and type_name:
            return type_name
    if category != "objects":
        return None
    if "timeOn" in data or "timeOff" in data:
        return "timedObject"
    if "animationBlock" in data:
        return "animatedObject"
    return "object" if "drawDistance" in data else "clump"


def node_keys():
    return set(properties(definition("nodeKeys")))


def asset_definition(type_name):
    """The asset keys of a type's root data (format.md 4): the properties of
    its definition and of the definitions it includes, without the node
    keys, which the Node panel edits; with its if/then rules."""
    node = definition(type_name)
    merged = {}
    rules = []
    for part in node.get("allOf", []):
        if "$ref" in part and not part["$ref"].endswith("/nodeKeys"):
            merged.update(properties(part))
        elif "if" in part:
            rules.append(part)
    merged.update(node.get("properties", {}))
    return {"type": "object", "description": node.get("description", ""),
            "properties": merged, "required": list(node.get("required", [])),
            "allOf": rules}


def enum_values(node):
    """The allowed values of an enum or const property, or None. A property
    that also takes a stored integer without a name (anyOf) offers its names;
    such an integer shows as not set until a name replaces it."""
    node = resolve(node)
    if "enum" in node:
        return list(node["enum"])
    if "const" in node:
        return [node["const"]]
    for option in node.get("anyOf", []):
        option = resolve(option)
        if "enum" in option:
            return list(option["enum"])
    return None


MAX_FLAGS = 31


def kind(node):
    """What editor a property gets: enum, flags, bool, int, float, string,
    vector, intvector, lines, intlists, object or unsupported (a map keyed
    by name, a list of objects)."""
    node = resolve(node)
    if enum_values(node) is not None:
        return "enum"
    types = node.get("type")
    if isinstance(types, list):
        types = [t for t in types if t != "null"][0]
    if types == "boolean":
        return "bool"
    if types == "integer":
        return "int"
    if types == "number":
        return "float"
    if types == "string":
        return "string"
    if types == "object":
        if not node.get("properties") and isinstance(node.get("additionalProperties"), dict):
            return "unsupported"
        return "object"
    if types == "array":
        items = resolve(node.get("items", {}))
        names = enum_values(items)
        fixed = node.get("minItems") is not None and node.get("minItems") == node.get("maxItems")
        # A flag set holds 31 names: Blender's enum values are signed 32-bit
        # integers, one bit per name. Longer lists (modelFlags) are lines.
        if names is not None and node.get("uniqueItems") and len(names) <= MAX_FLAGS:
            return "flags"
        if fixed and items.get("type") == "number":
            return "vector"
        if fixed and items.get("type") == "integer":
            return "intvector"
        if items.get("type") == "string" or (names and all(isinstance(n, str) for n in names)):
            return "lines"
        if (items.get("type") == "array" and
                resolve(items.get("items", {})).get("type") == "integer"):
            return "intlists"
    return "unsupported"


UINT32_MAX = 2 ** 32 - 1


def is_uint32(node):
    """Whether a property, or the items of an array property, hold unsigned
    32-bit integers (the schema's 0 to 4294967295)."""
    node = resolve(node)
    if node.get("type") == "array":
        node = resolve(node.get("items", {}))
    return (node.get("type") == "integer" and node.get("minimum", -1) >= 0
            and node.get("maximum") == UINT32_MAX)


def _integer_keys(node, found):
    """Adds to `found` each property name in `node` and below it with whether
    its integers are unsigned 32-bit."""
    if isinstance(node, dict):
        properties = node.get("properties")
        for key, child in (properties.items() if isinstance(properties, dict) else ()):
            target = resolve(child)
            items = resolve(target.get("items", {})) if target.get("type") == "array" else {}
            if target.get("type") == "integer" or items.get("type") == "integer":
                found.setdefault(key, set()).add(is_uint32(child))
        for child in node.values():
            _integer_keys(child, found)
    elif isinstance(node, list):
        for child in node:
            _integer_keys(child, found)


_uint32_keys = None


def uint32_keys():
    """Names of the gtasa keys whose integers are unsigned 32-bit wherever the
    schema uses the name. Blender's integers are signed 32-bit, so the add-on
    keeps such a value from 2^31 up as the signed integer with the same bits."""
    global _uint32_keys
    if _uint32_keys is None:
        found = {}
        _integer_keys(schema(), found)
        _uint32_keys = frozenset(k for k, kinds in found.items() if kinds == {True})
    return _uint32_keys


def _convert_words(value, word):
    if isinstance(value, bool):
        return value
    if isinstance(value, int):
        return word(value)
    if isinstance(value, list):
        return [_convert_words(v, word) for v in value]
    return value


def _convert_gtasa(data, word):
    if isinstance(data, dict):
        return {k: (_convert_words(v, word) if k in uint32_keys() else _convert_gtasa(v, word))
                for k, v in data.items()}
    if isinstance(data, list):
        return [_convert_gtasa(v, word) for v in data]
    return data


def to_blender(data):
    """gtasa data with each unsigned 32-bit value from 2^31 up as the signed
    32-bit integer of the same bits, which a Blender property can hold."""
    return _convert_gtasa(data, lambda v: v - 2 ** 32 if 2 ** 31 <= v <= UINT32_MAX else v)


def from_blender(data):
    """The inverse of to_blender: negative unsigned 32-bit values back as
    their bits."""
    return _convert_gtasa(data, lambda v: v + 2 ** 32 if -2 ** 31 <= v < 0 else v)


def default_value(node):
    """A value that satisfies the property's schema, for required keys."""
    node = resolve(node)
    values = enum_values(node)
    if values:
        return values[0]
    k = kind(node)
    if k == "bool":
        return False
    if k in ("int", "float"):
        low = node.get("minimum", node.get("exclusiveMinimum", 0))
        value = max(low, 0) if "maximum" not in node else min(max(low, 0), node["maximum"])
        if "exclusiveMinimum" in node and value <= node["exclusiveMinimum"]:
            value = node["exclusiveMinimum"] + 1
        return int(value) if k == "int" else float(value)
    if k in ("vector", "intvector"):
        size = node["minItems"]
        return [0] * size if k == "intvector" else [0.0] * size
    if k == "intlists":
        return []
    if k in ("flags", "lines"):
        return [""] if k == "lines" and node.get("minItems") else []
    if k == "object":
        result = {}
        for key in node.get("required", []):
            result[key] = default_value(node["properties"][key])
        return result
    return ""


def _value_matches(rule, value):
    rule = resolve(rule)
    if "not" in rule and _value_matches(rule["not"], value):
        return False
    allowed = enum_values(rule)
    return allowed is None or value in allowed


def _condition_matches(condition, values):
    for key in condition.get("required", []):
        if key not in values:
            return False
    for key, rule in condition.get("properties", {}).items():
        if key in values and not _value_matches(rule, values[key]):
            return False
    return True


def _condition_keys(condition):
    return set(condition.get("required", [])) | set(condition.get("properties", {}))


def _forbidden(branch):
    keys = []
    for option in resolve(branch).get("not", {}).get("anyOf", []):
        keys += option.get("required", [])
    keys += resolve(branch).get("not", {}).get("required", [])
    return keys


def forbidden_keys(node, values):
    """Keys excluded by the currently selected conditional schema branches."""
    keys = set()
    for rule in resolve(node).get("allOf", []):
        condition = rule.get("if")
        if not condition:
            continue
        branch = rule.get("then") if _condition_matches(condition, values) else rule.get("else")
        if branch:
            keys.update(_forbidden(branch))
    return keys


def apply_rules(node, values, changed):
    """Makes `values` (a dict) follow the if/then/else rules of the schema
    node that depend on the key just changed: adds keys a branch requires,
    removes keys it forbids, and drops keys a closed subtype does not have.
    Returns the keys that were removed."""
    removed = []
    for rule in resolve(node).get("allOf", []):
        condition = rule.get("if")
        if not condition or changed not in _condition_keys(condition):
            continue
        branch = rule.get("then") if _condition_matches(condition, values) else rule.get("else")
        if not branch:
            continue
        target = resolve(branch)
        for key in target.get("required", []):
            if key not in values:
                values[key] = default_value(properties(node).get(key) or
                                            target.get("properties", {}).get(key, {}))
        for key in _forbidden(branch):
            if key in values and key != changed:
                del values[key]
                removed.append(key)
        if "$ref" in branch and target.get("additionalProperties") is False:
            for key in list(values.keys()):
                if key not in target.get("properties", {}):
                    del values[key]
                    removed.append(key)
    return removed


def unknown_keys(node, values):
    known = set(properties(node))
    return [k for k in values.keys() if k not in known and not k.startswith("gltf2_")]
