# Temporary textures for the clothing view; source dictionaries stay on disk.

from pathlib import Path

import bpy
import numpy as np


def _file(directory, shape):
    folder = Path(bpy.path.abspath(directory))
    if not folder.is_dir():
        raise ValueError("clothing texture dictionary is not a directory: " + str(folder))
    files = sorted((p for p in folder.iterdir() if p.is_file() and p.suffix.lower() == ".png"),
                   key=lambda p: p.name.casefold(), reverse=True)
    if not files:
        raise ValueError("clothing texture dictionary has no PNG images: " + str(folder))
    suffix = {"fat": "_fat", "ripped": "_ripped"}.get(shape)
    variants = [p for p in files if suffix and p.stem.lower().endswith(suffix)]
    normal = [p for p in files if not p.stem.lower().endswith(("_fat", "_ripped"))]
    return (variants or normal or files)[0]


def cleanup(record):
    for name in record.get("materials", ()):
        material = bpy.data.materials.get(name)
        if material is not None and material.users == 0:
            bpy.data.materials.remove(material)
    for name in record.get("images", ()):
        image = bpy.data.images.get(name)
        if image is not None and image.users == 0:
            bpy.data.images.remove(image)


def apply(obj, context, weights):
    wm = context.window_manager
    normal = wm.gtasa_clothing_texture
    record = {"images": [], "materials": []}
    if not normal:
        return record
    folders = (normal, wm.gtasa_clothing_fat_texture or normal,
               wm.gtasa_clothing_muscle_texture or normal)
    try:
        images = []
        loaded = {}
        for shape, folder in zip(("normal", "fat", "ripped"), folders):
            path = str(_file(folder, shape))
            if path not in loaded:
                try:
                    image = bpy.data.images.load(path, check_existing=False)
                except RuntimeError as error:
                    raise ValueError("cannot load clothing preview PNG: " + path) from error
                record["images"].append(image.name)
                if not all(image.size) or not image.has_data:
                    raise ValueError("cannot load clothing preview PNG: " + path)
                loaded[path] = image
            images.append(loaded[path])
        width, height = images[0].size
        if any(tuple(image.size) != (width, height) for image in images):
            raise ValueError("clothing preview textures must have matching dimensions")
        pixels = []
        for image in images:
            values = np.empty(width * height * 4, dtype=np.float32)
            image.pixels.foreach_get(values)
            pixels.append(values.reshape((-1, 4)))
        mixed = pixels[0].copy()
        # Game texture blending mixes RGB texels and keeps normal's alpha.
        mixed[:, :3] = sum(values[:, :3] * weight for values, weight in zip(pixels, weights))
        mixed[:, :3] = np.floor(np.clip(mixed[:, :3], 0, 1) * 255) / 255
        image = bpy.data.images.new("GTA SA clothing texture preview", width, height, alpha=True)
        record["images"].append(image.name)
        image.pixels.foreach_set(mixed.ravel())
        image.update()
        material = bpy.data.materials.new("GTA SA clothing texture preview")
        record["materials"].append(material.name)
        material.use_nodes = True
        node = material.node_tree.nodes.new("ShaderNodeTexImage")
        node.image = image
        node.interpolation = "Closest"
        shader = material.node_tree.nodes.get("Principled BSDF")
        shader.inputs["Roughness"].default_value = 1
        material.node_tree.links.new(node.outputs["Color"], shader.inputs["Base Color"])
        material.node_tree.links.new(node.outputs["Alpha"], shader.inputs["Alpha"])
        obj.data.materials.clear()
        obj.data.materials.append(material)
        for polygon in obj.data.polygons:
            polygon.material_index = 0
        return record
    except Exception:
        cleanup(record)
        raise
