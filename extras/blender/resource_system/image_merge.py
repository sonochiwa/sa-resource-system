# Removes identical image copies introduced by Blender's unused-image export.

import hashlib
import json

from . import glb_file


def _key(document, binary, index):
    image = document["images"][index]
    metadata = {key: value for key, value in image.items() if key not in ("name", "bufferView")}
    payload = (hashlib.sha256(glb_file.view_bytes(document, binary, image["bufferView"])).hexdigest()
               if "bufferView" in image else "")
    return glb_file.image_name(image), json.dumps(metadata, sort_keys=True), payload


def deduplicate(document, binary):
    images = document.get("images", [])
    alternatives = glb_file.dds_links(document)
    samplers = glb_file.first_samplers(document)
    groups = {}
    for index in range(len(images)):
        key = (_key(document, binary, index),
               _key(document, binary, alternatives[index]) if index in alternatives else None)
        groups.setdefault(key, []).append(index)
    remap = list(range(len(images)))
    for copies in groups.values():
        # Different explicit material filters must not be collapsed. An
        # unused copy has no first-use sampler; keep the used image instead.
        filters = {tuple(samplers[index]) for index in copies if index in samplers}
        if len(filters) > 1:
            continue
        chosen = next((index for index in copies if index in samplers), copies[0])
        for index in copies:
            remap[index] = chosen
    kept = [index for index, target in enumerate(remap) if index == target]
    if len(kept) == len(images):
        return 0
    new_indices = {old: new for new, old in enumerate(kept)}
    remap = [new_indices[target] for target in remap]
    document["images"] = [images[index] for index in kept]
    for texture in document.get("textures", []):
        if "source" in texture:
            texture["source"] = remap[texture["source"]]
        for name in (glb_file.DDS_EXTENSION, "EXT_texture_webp", "KHR_texture_basisu"):
            alternative = texture.get("extensions", {}).get(name)
            if alternative and "source" in alternative:
                alternative["source"] = remap[alternative["source"]]
    # Unused buffer views remain valid; retaining them avoids disturbing
    # accessors or extension data that may share an image's storage.
    return len(images) - len(kept)
