from . import asset_users, dictionary_images, glb_file, ped_parts


def texture_infos(value):
    if isinstance(value, dict):
        for key, child in value.items():
            if key == "extras":
                continue
            if key.endswith("Texture") and isinstance(child, dict) and type(child.get("index")) is int:
                yield child
            yield from texture_infos(child)
    elif isinstance(value, list):
        for child in value:
            yield from texture_infos(child)


def sources(texture):
    result = set()
    if type(texture.get("source")) is int:
        result.add(texture["source"])
    for extension in texture.get("extensions", {}).values():
        if isinstance(extension, dict) and type(extension.get("source")) is int:
            result.add(extension["source"])
    return result


def scene_names(scene):
    names = set()
    for obj in ped_parts.export_objects(scene):
        for material in asset_users.materials(obj):
            for image in asset_users.images(material):
                names.add(image.name)
                path = image.filepath.replace("\\", "/").rsplit("/", 1)[-1]
                if path:
                    names.add(path.rsplit(".", 1)[0])
    return names


def references(document):
    for material in document.get("materials", []):
        values = material.get("extras", {}).get("gtasa", {})
        for parent, key in glb_file.EXTRAS_TEXTURES:
            value = values.get(parent, {}).get(key)
            if isinstance(value, str) and value:
                uri = "/" in value or "\\" in value or value.lower().endswith(".png")
                yield value, uri
    for node in document.get("nodes", []):
        values = node.get("extras", {}).get("gtasa", {})
        if values.get("role") == "root":
            for name in values.get("textures", {}):
                yield name, False


def referenced_views(value):
    if isinstance(value, dict):
        for key, child in value.items():
            if key == "bufferView" and type(child) is int:
                yield child
            yield from referenced_views(child)
    elif isinstance(value, list):
        for child in value:
            yield from referenced_views(child)


def linked_images(textures, needed):
    adjacency = {}
    for texture in textures:
        group = sources(texture)
        for index in group:
            adjacency.setdefault(index, set()).update(group)
    pending = list(needed)
    while pending:
        index = pending.pop()
        for other in adjacency.get(index, set()) - needed:
            needed.add(other)
            pending.append(other)


def retain(document, binary, names):
    images, textures = document.get("images", []), document.get("textures", [])
    infos = list(texture_infos(document.get("materials", [])))
    needed = set()
    for info in infos:
        index = info["index"]
        if not 0 <= index < len(textures):
            raise ValueError("material texture index is outside the exported texture list")
        needed.update(sources(textures[index]))
    connected_names = {images[i].get("name") for i in needed if 0 <= i < len(images)}
    scoped = {i for i, image in enumerate(images) if image.get("name") in names
              and (i in needed or image.get("name") not in connected_names)}
    needed.update(scoped)
    alternatives = set(glb_file.dds_links(document).values())
    for reference, uri in references(document):
        candidates = [i for i, image in enumerate(images) if i not in alternatives
                      and ((image.get("uri") == reference) if uri else
                           glb_file.image_name(image).lower() == glb_file.image_name({"name": reference}).lower())]
        owned = [i for i in candidates if images[i].get(dictionary_images.OWNED)]
        preferred = owned or [i for i in candidates if i in scoped or i in needed]
        if preferred or candidates:
            needed.add((preferred or candidates)[0])
    linked_images(textures, needed)
    if any(not 0 <= index < len(images) for index in needed):
        raise ValueError("texture image index is outside the exported image list")
    if len(needed) == len(images):
        return binary, 0
    image_remap = {old: new for new, old in enumerate(sorted(needed))}
    retained_textures = [i for i, texture in enumerate(textures) if sources(texture) & needed]
    texture_remap = {old: new for new, old in enumerate(retained_textures)}
    for info in infos:
        info["index"] = texture_remap[info["index"]]
    dropped_views = {image["bufferView"] for i, image in enumerate(images)
                     if i not in needed and "bufferView" in image}
    document["images"] = [image for i, image in enumerate(images) if i in needed]
    document["textures"] = [texture for i, texture in enumerate(textures) if i in texture_remap]
    for texture in document["textures"]:
        if "source" in texture:
            texture["source"] = image_remap[texture["source"]]
        for extension in texture.get("extensions", {}).values():
            if isinstance(extension, dict) and "source" in extension:
                extension["source"] = image_remap[extension["source"]]
    dropped_views.difference_update(referenced_views(document))
    if dropped_views:
        binary = glb_file._drop_views(document, binary, dropped_views)
    return binary, len(images) - len(needed)


def trim(path, scene, restored):
    document, binary = glb_file.read(path)
    dictionary_images.mark(document, binary, scene)
    binary, removed = retain(document, binary, scene_names(scene))
    cleaned = dictionary_images.clean(document)
    if removed or cleaned:
        glb_file.write(path, document, binary)
        images = document.get("images", [])
        uris = tuple(glb_file.image_name(image) for image in images
                     if image.get("uri") and glb_file.image_name(image) in restored[0])
        dds = tuple(glb_file.image_name(images[index]) for index in glb_file.dds_links(document)
                    if glb_file.image_name(images[index]) in restored[2])
        return uris, restored[1], dds
    return restored
