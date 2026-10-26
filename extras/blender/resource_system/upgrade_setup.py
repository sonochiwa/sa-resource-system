"""Validate the authoring dialog's upgrade settings before scene creation."""

import re
import math

from . import schema


def check(value, rule, path):
    rule = schema.resolve(rule)
    if "anyOf" in rule:
        for option in rule["anyOf"]:
            try:
                check(value, option, path)
                return
            except ValueError:
                pass
        raise ValueError(path + " is outside the allowed types or values")
    kind = rule.get("type")
    types = {"object": dict, "array": list, "string": str, "integer": int, "boolean": bool}
    if kind in types and type(value) is not types[kind]:
        raise ValueError(path + " must be " + kind)
    if kind == "number" and (type(value) not in (int, float) or not math.isfinite(value)):
        raise ValueError(path + " must be a finite number")
    if "enum" in rule and value not in rule["enum"]:
        raise ValueError(path + " is outside the allowed values")
    if kind == "object":
        if any(key not in value for key in rule.get("required", [])):
            raise ValueError(path + " is missing required settings")
        properties = rule.get("properties", {})
        if rule.get("additionalProperties") is False and set(value) - set(properties):
            raise ValueError(path + " has unknown settings")
        for key, child in value.items():
            if key in properties:
                check(child, properties[key], path + "." + key)
    elif kind == "array":
        if not rule.get("minItems", 0) <= len(value) <= rule.get("maxItems", len(value)):
            raise ValueError(path + " has an invalid number of entries")
        if rule.get("uniqueItems") and any(child in value[:i] for i, child in enumerate(value)):
            raise ValueError(path + " has duplicate entries")
        for child in value:
            check(child, rule.get("items", {}), path)
    elif kind == "string":
        if not rule.get("minLength", 0) <= len(value) <= rule.get("maxLength", len(value)):
            raise ValueError(path + " has an invalid length")
        if "pattern" in rule and not re.fullmatch(rule["pattern"], value):
            raise ValueError(path + " has invalid characters")
    elif kind in ("integer", "number"):
        if not rule.get("minimum", value) <= value <= rule.get("maximum", value):
            raise ValueError(path + " is outside the allowed range")
        if ("exclusiveMinimum" in rule and value <= rule["exclusiveMinimum"] or
                "exclusiveMaximum" in rule and value >= rule["exclusiveMaximum"]):
            raise ValueError(path + " is outside the allowed range")


def validate(settings):
    allowed = {"slot", "vehicles", "wheelSets", "shop", "linkedUpgrade"}
    if type(settings) is not dict or set(settings) - allowed:
        raise ValueError("Upgrade preparation accepts slot, fitment, pairing and shop settings")
    properties = schema.asset_definition("upgrade")["properties"]
    for key, value in settings.items():
        check(value, properties[key], key)
    if settings.get("slot") not in schema.enum_values(schema.definition("upgradeSlot")):
        raise ValueError("Choose a supported upgrade slot")
    if settings["slot"] != "wheel" and "wheelSets" in settings:
        raise ValueError("Wheel sets belong to wheel upgrades only")
    if settings["slot"] == "wheel" and not settings.get("wheelSets"):
        raise ValueError("Choose a wheel set for the wheel upgrade")
    if any(not path.lower().startswith("vehicles/") for path in settings.get("vehicles", [])):
        raise ValueError("Vehicle fitment needs logical paths such as vehicles/infernus")
    if "linkedUpgrade" in settings and not settings["linkedUpgrade"].lower().startswith("vehicles/upgrades/"):
        raise ValueError("Paired parts need a vehicles/upgrades logical path")
