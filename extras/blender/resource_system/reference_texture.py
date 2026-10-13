"""Check reference PNGs before reusing their original DDS data."""

import hashlib
from pathlib import Path
import tempfile
import urllib.parse

import bpy
import numpy as np
from bpy_extras.io_utils import ImportHelper

from . import asset_users, glb_file, gtasa_data


def imported_name(image):
    name = image.name.replace("\\", "/")
    pieces = name.split("/")
    # DragonFF uses dictionary.txd/texture/mip for imported TXD images.
    if len(pieces) == 3 and pieces[0].lower().endswith(".txd") and pieces[2] == "0":
        return pieces[1]
    return glb_file.image_name({"name": name})


def payload(path, document, binary, image):
    if "bufferView" in image:
        return glb_file.view_bytes(document, binary, image["bufferView"])
    uri = image.get("uri", "")
    parsed = urllib.parse.urlsplit(uri)
    if not uri or parsed.scheme or parsed.netloc or parsed.query or parsed.fragment:
        raise ValueError("reference image must be embedded or use a local relative URI")
    decoded = urllib.parse.unquote(parsed.path).replace("\\", "/")
    if Path(decoded).is_absolute() or ":" in decoded:
        raise ValueError("reference image URI must be relative")
    return (Path(path).parent / decoded).read_bytes()


def catalog(path):
    document, binary = glb_file.read(str(path))
    links = glb_file.dds_links(document)
    samplers = glb_file.first_samplers(document)
    uses = glb_file.first_uses(document)
    result = {}
    for index, image in enumerate(document.get("images", [])):
        if index in links.values():
            continue
        name = glb_file.image_name(image)
        key = name.casefold()
        if not name or key in result:
            raise ValueError("reference texture names must be nonempty and unique: " + name)
        png = payload(path, document, binary, image)
        if not png.startswith(b"\x89PNG\r\n\x1a\n"):
            raise ValueError(name + ": reference texture is not a PNG")
        dds = payload(path, document, binary, document["images"][links[index]]) if index in links else b""
        digest = hashlib.sha256(png).hexdigest()
        if dds and glb_file.dds_source(dds) != digest:
            raise ValueError(name + ": reference DDS does not match its PNG")
        hints = {}
        if index in uses:
            number, slot, _ = uses[index]
            if slot:
                slot_name = slot[1].removesuffix("Texture")
                hints = document["materials"][number].get("extras", {}).get("gtasa", {}).get("textureHints", {}).get(slot_name, {})
        result[key] = (name, png, digest, samplers.get(index), dds, hints)
    return result


def pixels(image):
    if not image.has_data or not all(image.size):
        raise ValueError(image.name + ": image pixels are unavailable")
    values = np.empty(image.size[0] * image.size[1] * 4, dtype=np.float32)
    image.pixels.foreach_get(values)
    if not np.isfinite(values).all():
        raise ValueError(image.name + ": image pixels must be finite")
    return values


def check_pixels(image, reference):
    if tuple(image.size) != tuple(reference.size):
        raise ValueError(image.name + ": reference texture dimensions differ")
    if image.colorspace_settings.name != reference.colorspace_settings.name:
        raise ValueError(image.name + ": reference texture color space differs")
    left, right = pixels(image), pixels(reference)
    if not np.allclose(left, right, rtol=0, atol=1e-6):
        raise ValueError(image.name + ": reference texture pixels differ, including alpha")


def prepare(images, path):
    """Stage packed reference images; caller owns them and commits node changes."""
    entries = catalog(path)
    result, loaded = {}, []
    try:
        with tempfile.TemporaryDirectory(prefix="gtasa_reference_") as directory:
            for index, image in enumerate(images):
                entry = entries.get(imported_name(image).casefold())
                if entry is None:
                    raise ValueError(image.name + ": no matching reference texture")
                name, png, digest, sampler, dds, _ = entry
                file = Path(directory) / (str(index) + ".png")
                file.write_bytes(png)
                copied = bpy.data.images.load(str(file), check_existing=False)
                loaded.append(copied)
                check_pixels(image, copied)
                copied.pack()
                copied.name = name
                copied.filepath = "//" + name + ".png"
                copied[glb_file.SHA256] = digest
                if sampler is not None:
                    copied[glb_file.SAMPLER] = sampler
                if dds:
                    copied[glb_file.DDS] = dds
                result[image] = copied
        return result
    except Exception:
        for image in loaded:
            bpy.data.images.remove(image)
        raise


def group_images(group):
    result, visited, pending = set(), set(), [group]
    while pending:
        tree = pending.pop()
        if tree in visited:
            continue
        visited.add(tree)
        for node in tree.nodes:
            image = getattr(node, "image", None)
            if image:
                result.add(image)
            child = getattr(node, "node_tree", None)
            if child:
                pending.append(child)
    return result


def input_images(socket, visited=None):
    visited = set() if visited is None else visited
    result = set()
    for link in socket.links:
        node = link.from_node
        if node in visited:
            continue
        visited.add(node)
        image = getattr(node, "image", None)
        if image:
            result.add(image)
        group = getattr(node, "node_tree", None)
        if group:
            # All images in a group are candidates; conflicting settings reject
            # the operation instead of guessing which group output is sampled.
            result.update(group_images(group))
        for source in node.inputs:
            result.update(input_images(source, visited))
    return result


def material_hints(material, entries):
    current = gtasa_data.read(material) or {}
    hints = current.setdefault("textureHints", {})
    slots = {"Base Color": "baseColor", "Metallic": "metallicRoughness",
             "Roughness": "metallicRoughness", "Normal": "normal", "Emission Color": "emissive"}
    for node in material.node_tree.nodes:
        if node.type != "BSDF_PRINCIPLED":
            continue
        for input_name, slot in slots.items():
            candidates = input_images(node.inputs[input_name])
            values = []
            for image in candidates:
                reference = entries[imported_name(image).casefold()][5]
                values.append({key: reference.get(key, default) for key, default in
                               (("compression", "auto"), ("mipmaps", True))}
                              | ({"rasterFormat": reference["rasterFormat"]} if "rasterFormat" in reference else {}))
            if values:
                if any(value != values[0] for value in values[1:]):
                    raise ValueError(material.name + ": texture graph has conflicting reference raster settings")
                hints.setdefault(slot, {}).update(values[0])
    return current


def copy_groups(tree, images, groups):
    for node in tree.nodes:
        image = getattr(node, "image", None)
        if image in images:
            node.image = images[image]
        group = getattr(node, "node_tree", None)
        if group:
            if group not in groups:
                groups[group] = group.copy()
                copy_groups(groups[group], images, groups)
            node.node_tree = groups[group]


def assign(obj, mesh, slots, materials):
    obj.data = mesh
    for index, link, material in slots:
        if link == "OBJECT" and material in materials:
            obj.material_slots[index].material = materials[material]


def reuse(objects, path):
    objects = [obj for obj in objects if obj.type == "MESH"]
    materials = set()
    for obj in objects:
        if obj.library or obj.override_library or obj.data.library or len(obj.users_scene) > 1:
            raise ValueError(obj.name + ": make the mesh local before reusing textures")
        materials.update(asset_users.materials(obj))
    source_images = set().union(*(asset_users.images(material) for material in materials))
    if not source_images:
        raise ValueError("select meshes with image textures")
    images = prepare(sorted(source_images, key=lambda image: image.name), path)
    copied_materials, groups, meshes = {}, {}, []
    try:
        entries = catalog(path)
        for material in materials:
            if not asset_users.images(material):
                continue
            copied = material.copy()
            copied_materials[material] = copied
            gtasa_data.write(copied, material_hints(material, entries))
            copy_groups(copied.node_tree, images, groups)
        for obj in objects:
            if not asset_users.materials(obj) & copied_materials.keys():
                continue
            mesh = obj.data.copy()
            slots = [(index, slot.link, slot.material) for index, slot in enumerate(obj.material_slots)]
            meshes.append((obj, obj.data, mesh, slots))
            for index, material in enumerate(mesh.materials):
                if material in copied_materials:
                    mesh.materials[index] = copied_materials[material]
            for variant in getattr(mesh, "gltf2_variant_mesh_data", ()):
                if variant.material in copied_materials:
                    variant.material = copied_materials[variant.material]
        for obj, _, mesh, slots in meshes:
            assign(obj, mesh, slots, copied_materials)
    except Exception:
        for obj, old, mesh, slots in meshes:
            obj.data = old
            for index, link, material in slots:
                if link == "OBJECT":
                    obj.material_slots[index].material = material
            bpy.data.meshes.remove(mesh)
        for material in copied_materials.values():
            bpy.data.materials.remove(material)
        for group in groups.values():
            bpy.data.node_groups.remove(group)
        for image in images.values():
            bpy.data.images.remove(image)
        raise
    return len(images)


class GTASA_OT_reuse_reference_textures(bpy.types.Operator, ImportHelper):
    """Reuse original PNG, DDS and sampling data for unchanged texture images"""
    bl_idname = "gtasa.reuse_reference_textures"
    bl_label = "Reuse Reference Textures"
    bl_options = {"REGISTER", "UNDO"}
    filename_ext = ".glb"
    filter_glob: bpy.props.StringProperty(default="*.glb", options={"HIDDEN"})

    @classmethod
    def poll(cls, context):
        return context.mode == "OBJECT" and any(obj.type == "MESH" for obj in context.selected_objects)

    def execute(self, context):
        try:
            count = reuse(context.selected_objects, self.filepath)
        except Exception as error:
            self.report({"ERROR"}, str(error))
            return {"CANCELLED"}
        self.report({"INFO"}, "reused %d unchanged reference textures; validate the export" % count)
        return {"FINISHED"}


def register():
    bpy.utils.register_class(GTASA_OT_reuse_reference_textures)


def unregister():
    bpy.utils.unregister_class(GTASA_OT_reuse_reference_textures)
