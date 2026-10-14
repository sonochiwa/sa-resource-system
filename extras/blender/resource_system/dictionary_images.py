import hashlib
import os
import uuid
from contextlib import contextmanager

import bpy

from . import gtasa_data, glb_file

CACHE = "_rs_dictionary_images"
UID = "_rs_dictionary_uid"
OWNED = "_rs_owned_dictionary_image"


def note(root, image, name):
    if UID in image and sum(other.get(UID) == image[UID] for other in bpy.data.images) != 1:
        raise ValueError("Copied dictionary images are ambiguous; load and assign a separate packed image")
    if UID not in image:
        image[UID] = uuid.uuid4().hex
    values = gtasa_data.as_plain(root.get(CACHE, {}))
    root[CACHE] = {**values, name: image[UID]}


@contextmanager
def staged(scene):
    identifiers = {identifier for root in scene.objects if CACHE in root
                   for identifier in gtasa_data.as_plain(root[CACHE]).values()}
    saved = []
    for identifier in identifiers:
        matches = [image for image in bpy.data.images if image.get(UID) == identifier]
        if not matches:
            raise ValueError("Dictionary image is missing; assign a packed image again")
        if len(matches) != 1:
            raise ValueError("Copied dictionary images are ambiguous; load and assign a separate packed image")
    try:
        for image in bpy.data.images:
            if image.get(UID) in identifiers:
                saved.append((image, image.filepath_raw))
                image.filepath_raw = "_rs_icon_" + image[UID] + ".png"
        yield
    finally:
        for image, path in saved:
            image.filepath_raw = path


def mark(document, binary, scene):
    by_id = {}
    for image in bpy.data.images:
        if UID in image:
            by_id.setdefault(image[UID], []).append(image)
    noted = {}
    for root in scene.objects:
        if CACHE not in root:
            continue
        for name, identifier in gtasa_data.as_plain(root[CACHE]).items():
            matches = by_id.get(identifier, [])
            if not matches:
                raise ValueError("Dictionary image is missing: " + name)
            if len(matches) != 1:
                raise ValueError("Copied dictionary images are ambiguous; load and assign a separate packed image")
            source = matches[0]
            matches = [image for image in document.get("images", [])
                       if image.get("name") == "_rs_icon_" + identifier
                       or (image.get(OWNED) and image.get("name") == name)]
            if not matches:
                matches = [image for image in document.get("images", []) if image.get("name") == source.name]
            if not matches and source.packed_file:
                digest = hashlib.sha256(bytes(source.packed_file.data)).digest()
                exported_name = os.path.splitext(os.path.basename(source.filepath))[0]
                for image in document.get("images", []):
                    if glb_file.image_name(image) not in (name, exported_name) or "bufferView" not in image:
                        continue
                    view = document["bufferViews"][image["bufferView"]]
                    start = view.get("byteOffset", 0)
                    if hashlib.sha256(binary[start:start + view["byteLength"]]).digest() == digest:
                        matches.append(image)
            if len(matches) != 1:
                raise ValueError("Cannot identify the exported dictionary image: " + name)
            matches[0]["name"] = name
            matches[0][OWNED] = True
            noted[name] = dict(source.items())
    return noted


def resolve(path, scene):
    document, binary = glb_file.read(path)
    noted = mark(document, binary, scene)
    if noted:
        glb_file.write(path, document, binary)
    return noted


def clean(document):
    changed = False
    for node in document.get("nodes", []):
        extras = node.get("extras", {})
        changed |= CACHE in extras
        extras.pop(CACHE, None)
    for image in document.get("images", []):
        changed |= OWNED in image or UID in image.get("extras", {})
        image.pop(OWNED, None)
        image.get("extras", {}).pop(UID, None)
    return changed
