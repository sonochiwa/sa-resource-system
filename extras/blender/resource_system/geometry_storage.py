"""Reuse private geometry slots and discard unreferenced known payload."""

import copy
from collections import Counter

from . import glb_file
from . import image_scope

EXTENSIONS = frozenset(("MSFT_texture_dds", "KHR_materials_unlit", "KHR_texture_transform"))


def closed(value):
    if isinstance(value, dict):
        for key, kind, allowed in (("extensions", dict, EXTENSIONS),
                                   ("extensionsUsed", list, EXTENSIONS),
                                   ("extensionsRequired", list, EXTENSIONS),
                                   ("extras", dict, {"gtasa"})):
            if key in value and (not isinstance(value[key], kind) or
                                 any(not isinstance(name, str) or name not in allowed for name in value[key])):
                return False
        return all(closed(child) for child in value.values())
    if isinstance(value, list):
        return all(closed(child) for child in value)
    return True


def eligible(document):
    buffers = document.get("buffers", [])
    return (len(buffers) == 1 and not buffers[0].get("uri") and
            all(view.get("buffer", 0) == 0 for view in document.get("bufferViews", [])) and
            closed(document))


def references(document):
    result = []
    for mesh in document.get("meshes", []):
        for primitive in mesh["primitives"]:
            result.extend(primitive["attributes"].values())
            if "indices" in primitive:
                result.append(primitive["indices"])
            for target in primitive.get("targets", []):
                result.extend(target.values())
    result.extend(skin["inverseBindMatrices"] for skin in document.get("skins", [])
                  if "inverseBindMatrices" in skin)
    for animation in document.get("animations", []):
        for sampler in animation["samplers"]:
            result.extend((sampler["input"], sampler["output"]))
    return Counter(result)


def install(document, previous, added):
    if (previous is not None and eligible(document) and
            references(document)[previous] == 1 and added == len(document["accessors"]) - 1):
        document["accessors"][previous] = document["accessors"].pop()
        return previous
    return added


def compact(document, binary):
    if not eligible(document):
        return
    used = references(document)
    if not used:
        return
    accessors = document["accessors"]
    # Keep slot numbers so inverse-bind references and opaque node data
    # do not change. Unused slots alias live data instead of retaining it.
    replacement = accessors[min(used)]
    for index in range(len(accessors)):
        if index not in used:
            accessors[index] = copy.deepcopy(replacement)
    views = set(image_scope.referenced_views(document))
    dropped = set(range(len(document.get("bufferViews", [])))) - views
    binary[:] = glb_file._drop_views(document, binary, dropped)
