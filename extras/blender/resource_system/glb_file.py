# Reads and rewrites glb files around Blender's glTF add-on. On import the
# add-on notes where each image came from and which sampler it had; after
# export it puts back what Blender changes on the way: images that came from
# a shared file by uri and were not edited are referenced by that uri again
# instead of being embedded, and samplers get their original filter mode
# when the image's interpolation was not changed (Blender writes minFilter
# LINEAR_MIPMAP_LINEAR or NEAREST_MIPMAP_NEAREST for every texture).

import hashlib
import json
import os
import struct

MAGIC = 0x46546C67
JSON_CHUNK = 0x4E4F534A
BIN_CHUNK = 0x004E4942
REPEAT = 10497

# Custom properties on Blender images; the exporter never writes image extras.
URI = "gtasa_uri"
SHA256 = "gtasa_sha256"
SAMPLER = "gtasa_sampler"


def read(path):
    """The JSON document and the BIN chunk of a glb."""
    with open(path, "rb") as f:
        data = f.read()
    magic, _, _ = struct.unpack_from("<III", data, 0)
    if magic != MAGIC:
        raise ValueError(path + " is not a glb file")
    offset = 12
    document, binary = None, b""
    while offset + 8 <= len(data):
        length, kind = struct.unpack_from("<II", data, offset)
        chunk = data[offset + 8:offset + 8 + length]
        if kind == JSON_CHUNK:
            document = json.loads(chunk.decode("utf-8"))
        elif kind == BIN_CHUNK:
            binary = chunk
        offset += 8 + length
    return document, binary


def write(path, document, binary):
    text = json.dumps(document, separators=(",", ":")).encode("utf-8")
    text += b" " * (-len(text) % 4)
    binary = binary + b"\0" * (-len(binary) % 4)
    total = 12 + 8 + len(text) + (8 + len(binary) if binary else 0)
    with open(path, "wb") as f:
        f.write(struct.pack("<III", MAGIC, 2, total))
        f.write(struct.pack("<II", len(text), JSON_CHUNK) + text)
        if binary:
            f.write(struct.pack("<II", len(binary), BIN_CHUNK) + binary)


def image_name(image):
    """The texture name the loader gives an image: its name, else the file
    stem of its uri, without Blender's .NNN suffix."""
    name = image.get("name") or os.path.splitext(os.path.basename(image.get("uri", "")))[0]
    stem, dot, number = name.rpartition(".")
    return stem if dot and len(number) == 3 and number.isdigit() else name


def view_bytes(document, binary, index):
    view = document["bufferViews"][index]
    start = view.get("byteOffset", 0)
    return binary[start:start + view["byteLength"]]


def base_samplers(document):
    """The sampler of the first material that uses each image as base colour
    (format.md 3.8), as [magFilter, minFilter, wrapS, wrapT]."""
    found = {}
    textures = document.get("textures", [])
    samplers = document.get("samplers", [])
    for material in document.get("materials", []):
        info = material.get("pbrMetallicRoughness", {}).get("baseColorTexture")
        if not info or info.get("index", -1) >= len(textures):
            continue
        texture = textures[info["index"]]
        source = texture.get("source")
        if source is None or source in found:
            continue
        sampler = samplers[texture["sampler"]] if "sampler" in texture else {}
        found[source] = [sampler.get("magFilter", 0), sampler.get("minFilter", 0),
                         sampler.get("wrapS", REPEAT), sampler.get("wrapT", REPEAT)]
    return found


def image_origins(path):
    """For every image of a glb: its name, its uri (empty when embedded), the
    SHA-256 of the file the uri names (empty when not found) and the base
    colour sampler (None when no material uses it)."""
    document, _ = read(path)
    samplers = base_samplers(document)
    origins = []
    for index, image in enumerate(document.get("images", [])):
        uri = image.get("uri", "")
        digest = ""
        if uri and not uri.startswith("data:"):
            file = os.path.normpath(os.path.join(os.path.dirname(path), uri))
            if os.path.isfile(file):
                with open(file, "rb") as f:
                    digest = hashlib.sha256(f.read()).hexdigest()
        origins.append((image_name(image), uri, digest, samplers.get(index)))
    return origins


def triangle_counts(path):
    """Triangles per mesh name as the file stores them."""
    document, _ = read(path)
    accessors = document.get("accessors", [])
    counts = {}
    for mesh in document.get("meshes", []):
        total = 0
        for primitive in mesh.get("primitives", []):
            if primitive.get("mode", 4) != 4:
                continue
            source = primitive.get("indices", primitive["attributes"].get("POSITION"))
            total += accessors[source]["count"] // 3 if source is not None else 0
        counts[mesh.get("name", "")] = counts.get(mesh.get("name", ""), 0) + total
    return counts


def _drop_views(document, binary, dropped):
    """Removes buffer views and repacks the BIN chunk."""
    views = document.get("bufferViews", [])
    remap, packed = {}, bytearray()
    kept = []
    for index, view in enumerate(views):
        if index in dropped:
            continue
        data = view_bytes(document, binary, index)
        packed += b"\0" * (-len(packed) % 4)
        view["byteOffset"] = len(packed)
        packed += data
        remap[index] = len(kept)
        kept.append(view)
    document["bufferViews"] = kept
    for accessor in document.get("accessors", []):
        if "bufferView" in accessor:
            accessor["bufferView"] = remap[accessor["bufferView"]]
        sparse = accessor.get("sparse")
        if sparse:
            sparse["indices"]["bufferView"] = remap[sparse["indices"]["bufferView"]]
            sparse["values"]["bufferView"] = remap[sparse["values"]["bufferView"]]
    for image in document.get("images", []):
        if "bufferView" in image:
            image["bufferView"] = remap[image["bufferView"]]
    if document.get("buffers"):
        document["buffers"][0]["byteLength"] = len(packed)
    return bytes(packed)


def _restore_uris(document, binary, images):
    dropped = set()
    restored = []
    for image in document.get("images", []):
        source = images.get(image_name(image))
        if not source or "bufferView" not in image or not source.get(URI):
            continue
        data = view_bytes(document, binary, image["bufferView"])
        if hashlib.sha256(data).hexdigest() != source.get(SHA256):
            continue
        dropped.add(image.pop("bufferView"))
        image.pop("mimeType", None)
        image["uri"] = source[URI]
        restored.append(image_name(image))
    return dropped, restored


def _restore_samplers(document, images):
    samplers = document.setdefault("samplers", [])
    restored = 0
    for texture in document.get("textures", []):
        source = texture.get("source")
        if source is None:
            continue
        original = images.get(image_name(document["images"][source]), {}).get(SAMPLER)
        if not original:
            continue
        current = samplers[texture["sampler"]] if "sampler" in texture else {}
        same_interpolation = current.get("magFilter", 0) == original[0] or (
            original[0] == 0 and current.get("magFilter") == 9729)
        same_wrap = (current.get("wrapS", REPEAT), current.get("wrapT", REPEAT)) == (
            original[2], original[3])
        if not same_interpolation or not same_wrap or current.get("minFilter") == original[1]:
            continue
        wanted = {k: v for k, v in zip(("magFilter", "minFilter", "wrapS", "wrapT"), original)
                  if v and not (k.startswith("wrap") and v == REPEAT)}
        if wanted not in samplers:
            samplers.append(wanted)
        texture["sampler"] = samplers.index(wanted)
        restored += 1
    return restored


def restore(path, images):
    """Rewrites an exported glb with the image origins noted at import.
    `images` maps a texture name to its noted properties. Returns the names
    of the images put back as uris and the count of restored samplers."""
    document, binary = read(path)
    dropped, restored = _restore_uris(document, binary, images)
    samplers = _restore_samplers(document, images)
    if dropped:
        binary = _drop_views(document, binary, dropped)
    if dropped or samplers:
        write(path, document, binary)
    return restored, samplers
