# Reads and rewrites glb files around Blender's glTF add-on. On import the
# add-on notes where each image came from, which sampler it had and the DDS
# it carried; after export it puts back what Blender changes on the way:
# images that came from a shared file by uri and were not edited are
# referenced by that uri again instead of being embedded, the texture of each
# image's first use, whose sampler the loader reads, gets its original filter
# mode when the image's interpolation was not changed (Blender writes
# minFilter LINEAR_MIPMAP_LINEAR or NEAREST_MIPMAP_NEAREST for every
# texture), each image whose PNG is still the one its DDS was
# made from gets that DDS back (Blender drops MSFT_texture_dds), and the
# unsigned 32-bit gtasa values kept as signed integers get their bits back.

import hashlib
import math
import json
import os
import struct
import urllib.parse

from . import schema

MAGIC = 0x46546C67
JSON_CHUNK = 0x4E4F534A
BIN_CHUNK = 0x004E4942
REPEAT = 10497


def has_negative_zero(value):
    if isinstance(value, dict):
        return any(has_negative_zero(child) for child in value.values())
    if isinstance(value, list):
        return any(has_negative_zero(child) for child in value)
    return type(value) is float and value == 0. and math.copysign(1., value) < 0.

# The extras key of the format's data.
KEY = "gtasa"
# Custom properties on Blender images; the exporter never writes image extras.
URI = "gtasa_uri"
SHA256 = "gtasa_sha256"
SAMPLER = "gtasa_sampler"
# The embedded DDS as bytes, or the uri of the DDS next to a shared PNG.
DDS = "gtasa_dds"
DDS_URI = "gtasa_dds_uri"

DDS_EXTENSION = "MSFT_texture_dds"
DDS_MIME = "image/vnd-ms.dds"
# A DDS records the SHA-256 of the PNG it was made from after this tag, in
# the reserved words of its header (format.md 13.1).
DDS_TAG = b"PNGH"
DDS_TAG_OFFSET = 32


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
            document = json.loads(chunk.decode("utf-8"),
                                  parse_int=lambda value: -0.0 if value == "-0" else int(value))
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


def _strip_suffix(name):
    stem, dot, number = name.rpartition(".")
    return stem if dot and len(number) == 3 and number.isdigit() else name


def image_name(image):
    """The texture name the loader gives an image: its name without
    Blender's .NNN suffix, else the file stem of its uri."""
    if image.get("name"):
        return _strip_suffix(image["name"])
    return uri_name(image.get("uri", ""))


def uri_name(uri):
    """The texture name a uri stands for: the file stem of its decoded
    path."""
    stem = os.path.basename(urllib.parse.unquote(uri).replace("\\", "/"))
    return stem.rpartition(".")[0] if "." in stem else stem


def reference_name(reference):
    """The texture name a texture reference of the material extras stands
    for: the file stem of a uri, else the name without Blender's suffix."""
    if "/" in reference or reference.endswith(".png"):
        return uri_name(reference)
    return _strip_suffix(reference)


def view_bytes(document, binary, index):
    view = document["bufferViews"][index]
    start = view.get("byteOffset", 0)
    return binary[start:start + view["byteLength"]]


# The texture slots of a material in the order the loader meets them.
TEXTURE_SLOTS = (("pbrMetallicRoughness", "baseColorTexture"),
                 ("pbrMetallicRoughness", "metallicRoughnessTexture"),
                 (None, "normalTexture"), (None, "occlusionTexture"), (None, "emissiveTexture"))
# The texture names of the material extras, met after the texture slots.
EXTRAS_TEXTURES = (("envMap", "texture"), ("specular", "texture"), ("dualTexture", "texture"),
                   ("bumpMap", "texture"), ("bumpMap", "bumpedTexture"))


def _slot_info(material, slot):
    parent, key = slot
    holder = material.get(parent, {}) if parent else material
    info = holder.get(key) if isinstance(holder, dict) else None
    return info if isinstance(info, dict) else None


def first_uses(document):
    """Per image index, the use the loader takes its sampler from (format.md
    5.8): the first material that uses the image and, within it, the first
    of its texture slots, then of its extras texture names. A use is
    (material index, slot, texture index), slot and texture index None for
    an extras name, which samples without a glTF sampler."""
    images = document.get("images", [])
    textures = document.get("textures", [])
    dds = set(dds_links(document).values())
    by_name = {}
    for index, image in enumerate(images):
        if index not in dds:
            by_name.setdefault(image_name(image).lower(), index)
    uses = {}
    for number, material in enumerate(document.get("materials", [])):
        for slot in TEXTURE_SLOTS:
            info = _slot_info(material, slot)
            texture = info.get("index", -1) if info else -1
            if not 0 <= texture < len(textures):
                continue
            source = textures[texture].get("source")
            if isinstance(source, int) and source not in dds:
                uses.setdefault(source, (number, slot, texture))
        extras = material.get("extras", {})
        gtasa = extras.get(KEY, {}) if isinstance(extras, dict) else {}
        for parent, key in EXTRAS_TEXTURES:
            effect = gtasa.get(parent) if isinstance(gtasa, dict) else None
            reference = effect.get(key) if isinstance(effect, dict) else None
            if isinstance(reference, str) and reference:
                index = by_name.get(reference_name(reference).lower())
                if index is not None:
                    uses.setdefault(index, (number, None, None))
    return uses


def _sampler_values(document, texture):
    samplers = document.get("samplers", [])
    sampler = samplers[texture["sampler"]] if "sampler" in texture else {}
    return [sampler.get("magFilter", 0), sampler.get("minFilter", 0),
            sampler.get("wrapS", REPEAT), sampler.get("wrapT", REPEAT)]


def first_samplers(document):
    """The sampler of each image's first use (first_uses), as [magFilter,
    minFilter, wrapS, wrapT]; images first used by an extras name have
    none."""
    textures = document.get("textures", [])
    return {image: _sampler_values(document, textures[texture])
            for image, (_, _, texture) in first_uses(document).items()
            if texture is not None}


def dds_links(document):
    """Per image index, the index of the DDS image that MSFT_texture_dds names
    on a texture whose source it is (the first such texture)."""
    links = {}
    count = len(document.get("images", []))
    for texture in document.get("textures", []):
        source = texture.get("source")
        dds = texture.get("extensions", {}).get(DDS_EXTENSION, {}).get("source")
        if (isinstance(source, int) and isinstance(dds, int) and dds != source
                and 0 <= dds < count and source not in links):
            links[source] = dds
    return links


def dds_source(dds):
    """The SHA-256 of the PNG a DDS was made from, or an empty string."""
    start = DDS_TAG_OFFSET + len(DDS_TAG)
    if len(dds) < start + 32 or dds[DDS_TAG_OFFSET:start] != DDS_TAG:
        return ""
    return dds[start:start + 32].hex()


def image_origins(path):
    """For every image of a glb that is not a DDS: its name, its uri (empty
    when embedded), the SHA-256 of the file the uri names (empty when not
    found), the sampler of its first use (None when no texture slot is its
    first use), and its DDS: the bytes of an embedded one, or the uri of one
    next to its file."""
    document, binary = read(path)
    samplers = first_samplers(document)
    links = dds_links(document)
    images = document.get("images", [])
    origins = []
    for index, image in enumerate(images):
        if index in links.values():
            continue
        uri = image.get("uri", "")
        digest = ""
        if uri and not uri.startswith("data:"):
            file = os.path.normpath(os.path.join(os.path.dirname(path),
                                                 urllib.parse.unquote(uri)))
            if os.path.isfile(file):
                with open(file, "rb") as f:
                    digest = hashlib.sha256(f.read()).hexdigest()
        dds, dds_uri = b"", ""
        if index in links:
            target = images[links[index]]
            if "bufferView" in target:
                dds = view_bytes(document, binary, target["bufferView"])
            else:
                dds_uri = target.get("uri", "")
        origins.append((image_name(image), uri, digest, samplers.get(index), dds, dds_uri))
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


def _image_properties(image, images, document=None, binary=None):
    # Blender names identify datablocks; stripping .NNN here would merge
    # different imports before the loader gives textures their game names.
    name = image.get("name")
    # The glTF exporter can use a PNG filename instead of the datablock
    # name. Match unchanged image bytes before using that ambiguous name.
    candidates = [properties for key, properties in images.items()
                  if _strip_suffix(key) == image_name(image)]
    if image.get("uri"):
        matched = [properties for properties in candidates
                   if properties.get(URI) == image["uri"]]
    elif document is not None and binary is not None and "bufferView" in image:
        digest = hashlib.sha256(view_bytes(document, binary, image["bufferView"])).hexdigest()
        matched = [properties for properties in candidates
                   if properties.get(SHA256) == digest
                   or (properties.get(DDS) and dds_source(bytes(properties[DDS][:68])) == digest)]
    else:
        matched = []
    if len(matched) == 1:
        return matched[0]
    if name in images:
        return images[name]
    return images.get(image_name(image), {})


def _restore_uris(document, binary, images):
    dropped = set()
    restored = []
    for image in document.get("images", []):
        source = _image_properties(image, images, document, binary)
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


def _texture_users(document, texture):
    """The material texture slots that name a texture."""
    return [(material, slot) for material in document.get("materials", [])
            for slot in TEXTURE_SLOTS
            if (_slot_info(material, slot) or {}).get("index") == texture]


def _restore_samplers(document, binary, images):
    """Gives the texture of each image's first use, the one the loader takes
    the sampler from, the noted sampler back when Blender kept its
    interpolation and wrap; a texture other slots share is copied for the
    first use, so their samplers stay as exported."""
    samplers = document.setdefault("samplers", [])
    textures = document.get("textures", [])
    materials = document.get("materials", [])
    restored = 0
    for source, (number, slot, index) in first_uses(document).items():
        original = _image_properties(document["images"][source], images, document, binary).get(SAMPLER)
        if index is None or not original:
            continue
        current = _sampler_values(document, textures[index])
        # An omitted glTF magFilter means LINEAR, in either direction.
        same_interpolation = (current[0] or 9729) == (original[0] or 9729)
        if (not same_interpolation or tuple(current[2:]) != tuple(original[2:])
                or current[1] == original[1]):
            continue
        wanted = {k: v for k, v in zip(("magFilter", "minFilter", "wrapS", "wrapT"), original)
                  if v and not (k.startswith("wrap") and v == REPEAT)}
        if wanted not in samplers:
            samplers.append(wanted)
        if len(_texture_users(document, index)) > 1:
            textures.append(json.loads(json.dumps(textures[index])))
            index = len(textures) - 1
            _slot_info(materials[number], slot)["index"] = index
        textures[index]["sampler"] = samplers.index(wanted)
        restored += 1
    return restored


def _link_dds(document, image, dds):
    """Names the DDS image on every texture of the image, adding a texture
    for an image no texture uses (an environment map named by extras)."""
    textures = document.setdefault("textures", [])
    linked = False
    for texture in textures:
        if texture.get("source") == image:
            texture.setdefault("extensions", {})[DDS_EXTENSION] = {"source": dds}
            linked = True
    if not linked:
        textures.append({"source": image, "extensions": {DDS_EXTENSION: {"source": dds}}})


def _attach_dds(document, binary, images):
    """Gives back its DDS to every image whose PNG is still the one the DDS
    was made from: embedded beside an embedded PNG whose SHA-256 the DDS
    records, by uri beside a PNG put back by uri. Returns the new BIN chunk
    and the names of the images that got their DDS."""
    packed = bytearray(binary)
    attached = []
    gltf_images = document.get("images", [])
    for index in range(len(gltf_images)):
        image = gltf_images[index]
        noted = _image_properties(image, images, document, packed)
        dds_image = None
        if "uri" in image and noted.get(DDS_URI):
            dds_image = {"uri": noted[DDS_URI]}
        elif "bufferView" in image and noted.get(DDS):
            dds = bytes(noted[DDS])
            png = view_bytes(document, bytes(packed), image["bufferView"])
            if dds_source(dds) != hashlib.sha256(png).hexdigest():
                continue
            packed += b"\0" * (-len(packed) % 4)
            views = document.setdefault("bufferViews", [])
            views.append({"buffer": 0, "byteOffset": len(packed), "byteLength": len(dds)})
            packed += dds
            dds_image = {"mimeType": DDS_MIME, "bufferView": len(views) - 1}
        if dds_image is None:
            continue
        dds_image["name"] = image_name(image) + ".dds"
        gltf_images.append(dds_image)
        _link_dds(document, index, len(gltf_images) - 1)
        attached.append(image_name(image))
    if attached:
        used = document.setdefault("extensionsUsed", [])
        if DDS_EXTENSION not in used:
            used.append(DDS_EXTENSION)
        buffers = document.setdefault("buffers", [{}])
        buffers[0]["byteLength"] = len(packed)
    return bytes(packed), attached


def _restore_words(document):
    """Puts back the unsigned 32-bit gtasa values the add-on keeps as signed
    integers in Blender (schema.to_blender). Returns the count of extras
    changed."""
    changed = 0
    for kind in ("nodes", "meshes", "materials"):
        for item in document.get(kind, []):
            extras = item.get("extras")
            gtasa = extras.get(KEY) if isinstance(extras, dict) else None
            if not isinstance(gtasa, dict):
                continue
            restored = schema.from_blender(gtasa)
            if restored != gtasa:
                extras[KEY] = restored
                changed += 1
    return changed


def restore(path, images):
    """Rewrites an exported glb with the image origins noted at import and
    the gtasa values Blender cannot hold as stored. `images` maps a texture
    datablock name to its noted properties. Returns the names of the images put back as
    uris, the count of restored samplers and the names of the images that got
    their DDS back."""
    from . import image_merge
    document, binary = read(path)
    dropped, restored = _restore_uris(document, binary, images)
    samplers = _restore_samplers(document, binary, images)
    if dropped:
        binary = _drop_views(document, binary, dropped)
    binary, attached = _attach_dds(document, binary, images)
    merged = image_merge.deduplicate(document, binary)
    words = _restore_words(document)
    if dropped or samplers or attached or words or merged:
        write(path, document, binary)
    return restored, samplers, attached
