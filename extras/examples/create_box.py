"""Regenerate the original box example with the enabled Blender add-on."""

from pathlib import Path

import bpy


def paint(material, color):
    material.use_nodes = True
    material.diffuse_color = color
    shader = material.node_tree.nodes.get("Principled BSDF")
    shader.inputs["Base Color"].default_value = color
    shader.inputs["Metallic"].default_value = 0.0
    shader.inputs["Roughness"].default_value = 1.0


def create_box(destination):
    if bpy.context.mode != "OBJECT":
        raise ValueError("Switch to Object Mode before creating the example")
    if bpy.ops.gtasa.new_object(model_name="rs_example_box") != {"FINISHED"}:
        raise RuntimeError("The world-object scene could not be created")
    scene = bpy.context.scene
    body = next(obj for obj in scene.objects if obj.type == "MESH")
    collision = next(obj for obj in scene.objects if "collision" in obj.get("gtasa", {}))
    for vertex in body.data.vertices:
        vertex.co.z *= 1.5
    body.data.update()
    collision.location.z = 0.75
    collision.scale.z = 1.5
    material = body.data.materials[0]
    material.name = "Box orange"
    paint(material, (0.36, 0.13, 0.03, 1.0))
    accent = bpy.data.materials.new("Box blue")
    paint(accent, (0.02, 0.20, 0.55, 1.0))
    body.data.materials.append(accent)
    body.data.polygons[1].material_index = 1
    destination = Path(destination).resolve()
    destination.parent.mkdir(parents=True, exist_ok=True)
    result = bpy.ops.export_scene.gtasa_glb(filepath=str(destination), validate=False)
    if result != {"FINISHED"}:
        raise RuntimeError("The example could not be exported")
    return scene


if __name__ == "__main__":
    create_box(Path(__file__).resolve().parent / "box/objects/rs_example_box.glb")
