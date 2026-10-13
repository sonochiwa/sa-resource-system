import math

import bpy
import bmesh
from mathutils import Matrix

from . import clothing, clothing_source, clothing_view, gtasa_data, ped_parts, templates
from .diagnostics import Results


def check_source(scene, obj):
    if obj is None or obj.type != "MESH" or obj.name not in scene.objects:
        raise ValueError("Select one skinned clothing mesh in this scene")
    if obj.name not in {part.name for part in ped_parts.export_objects(scene)}:
        raise ValueError("Select the original mesh, not a temporary preview or bone helper")
    rig = ped_parts.armature(obj)
    if rig is None or rig.type != "ARMATURE" or rig.name not in scene.objects:
        raise ValueError("The mesh needs one Armature modifier and a skeleton in this scene")
    modifier = next(iter(obj.modifiers)) if len(obj.modifiers) == 1 else None
    if modifier is None or not modifier.use_vertex_groups or modifier.use_bone_envelopes:
        raise ValueError("Use one Armature modifier with vertex groups and no bone envelopes")
    if ped_parts.bone_parent(obj, rig)[0] is not None:
        raise ValueError("Parent the clothing mesh to the armature object, not a bone")
    if any(modifier.type != "ARMATURE" for modifier in obj.modifiers):
        raise ValueError("Apply geometry modifiers before preparing clothing shapes")
    if obj.data.shape_keys or obj.constraints or obj.animation_data:
        raise ValueError("Use a mesh without shape keys, constraints or animation")
    if rig.constraints or any(bone.constraints for bone in rig.pose.bones):
        raise ValueError("Use a skeleton without constraints")
    findings = Results()
    clothing._skeleton(rig, findings)
    ped_parts.check_weights(obj, rig, findings)
    if not 1 <= len(obj.data.vertices) <= 65535 or not obj.data.polygons:
        raise ValueError("Clothing needs faces and 1-65535 vertices")
    if any(not math.isfinite(value) for vertex in obj.data.vertices for value in vertex.co):
        raise ValueError("The mesh has non-finite coordinates")
    groups = {group.index for group in obj.vertex_groups if group.name in rig.data.bones}
    if any(sum(g.group in groups and g.weight > 0 for g in vertex.groups) > 4
           for vertex in obj.data.vertices):
        raise ValueError("Each clothing vertex needs at most four bone influences")
    if obj.data.attributes.get("_VERTEX_ID"):
        clothing._vertex_ids(obj, findings)
    errors = [message for level, _, message in findings if level == "ERROR"]
    if errors:
        raise ValueError("; ".join(errors))
    matrices = (rig.matrix_world, obj.matrix_world)
    if any(not math.isfinite(value) for matrix in matrices for row in matrix for value in row):
        raise ValueError("The mesh and skeleton transforms must be finite")
    if any(abs(matrix.determinant()) < 1e-12 for matrix in matrices):
        raise ValueError("The mesh and skeleton transforms must be invertible")
    return rig


def make_shape(scene, source, rig, bake, shape):
    obj = source.copy()
    obj.data = source.data.copy()
    scene.collection.objects.link(obj)
    obj.name = shape
    obj.data.name = shape
    obj.animation_data_clear()
    obj.hide_viewport = False
    obj.hide_render = False
    obj.hide_select = False
    obj.parent = rig
    obj.parent_type = "OBJECT"
    obj.parent_bone = ""
    obj.matrix_parent_inverse = Matrix.Identity(4)
    obj.matrix_basis = Matrix.Identity(4)
    obj.data.transform(bake)
    if bake.determinant() < 0:
        obj.data.flip_normals()
    triangulate(obj.data)
    if clothing_source.CACHE in obj.data:
        del obj.data[clothing_source.CACHE]
    attribute = obj.data.attributes.get("_VERTEX_ID")
    if attribute is None:
        attribute = obj.data.attributes.new("_VERTEX_ID", "FLOAT", "POINT")
        for index, item in enumerate(attribute.data):
            item.value = index
    gtasa_data.write(obj, {"bodyShape": shape})
    for modifier in obj.modifiers:
        modifier.object = rig
    return obj


def triangulate(mesh):
    if all(len(face.vertices) == 3 for face in mesh.polygons):
        return
    normals = [tuple(item.vector) for item in mesh.corner_normals] if mesh.has_custom_normals else None
    bm = bmesh.new()
    try:
        bm.from_mesh(mesh)
        marker_name = "_rs_clothing_corner"
        while mesh.attributes.get(marker_name):
            marker_name += "_"
        marker = bm.loops.layers.int.new(marker_name)
        index = 0
        for face in bm.faces:
            for loop in face.loops:
                loop[marker] = index
                index += 1
        bmesh.ops.triangulate(bm, faces=list(bm.faces), quad_method="FIXED",
                              ngon_method="EAR_CLIP")
        bm.to_mesh(mesh)
    finally:
        bm.free()
    attribute = mesh.attributes.get(marker_name)
    if normals:
        mesh.normals_split_custom_set([normals[item.value] for item in attribute.data])
    mesh.attributes.remove(attribute)
    mesh.update()


def prepare(context, source, name):
    original_rig = check_source(context.scene, source)
    name = templates.model_name(name, "clothes/models")
    previous = context.scene
    category = context.window_manager.gtasa_category
    before = templates.snapshot()
    bake = original_rig.matrix_world.inverted() @ source.matrix_world
    try:
        scene = bpy.data.scenes.new(name)
        context.window.scene = scene
        rig = original_rig.copy()
        rig.data = original_rig.data.copy()
        scene.collection.objects.link(rig)
        rig.name = name
        rig.hide_viewport = False
        rig.hide_render = False
        rig.hide_select = False
        rig.parent = None
        rig.matrix_world = Matrix.Identity(4)
        rig.animation_data_clear()
        rig.data.pose_position = "REST"
        for bone in rig.pose.bones:
            bone.matrix_basis = Matrix.Identity(4)
        gtasa_data.write(rig, {"role": "root"})
        shapes = [make_shape(scene, source, rig, bake, shape) for shape in clothing.SHAPES]
        context.window_manager.gtasa_category = "clothes/models"
        for obj in scene.objects:
            obj.select_set(False)
        for obj in shapes:
            obj.hide_set(obj != shapes[0])
        shapes[0].select_set(True)
        context.view_layer.objects.active = shapes[0]
        context.view_layer.update()
        errors = [message for level, _, message in clothing.check(scene) if level == "ERROR"]
        if errors:
            raise ValueError("; ".join(errors))
        return scene
    except Exception:
        templates.rollback(context, previous, category, before)
        raise


class GTASA_OT_prepare_clothing(bpy.types.Operator):
    """Copy one skinned mesh into matching normal, fat and muscle clothing shapes"""
    bl_idname = "gtasa.prepare_clothing"
    bl_label = "Prepare CJ Clothing Shapes"
    bl_options = {"REGISTER", "UNDO"}

    model_name: bpy.props.StringProperty(name="Clothing model name", default="new_clothing")

    @classmethod
    def poll(cls, context):
        return (context.window is not None and context.mode == "OBJECT"
                and len(context.selected_objects) == 1 and context.object is not None
                and context.object.type == "MESH")

    def invoke(self, context, event):
        return context.window_manager.invoke_props_dialog(self)

    def execute(self, context):
        try:
            prepare(context, context.object, self.model_name)
        except (ValueError, RuntimeError, OSError) as error:
            self.report({"ERROR"}, str(error))
            return {"CANCELLED"}
        self.report({"INFO"}, "Three matching shapes prepared in a new scene; edit fat and "
                    "muscle positions without changing IDs or topology, then validate")
        return {"FINISHED"}


class GTASA_OT_edit_clothing_shape(bpy.types.Operator):
    """Show and select an original clothing shape for editing"""
    bl_idname = "gtasa.edit_clothing_shape"
    bl_label = "Edit Clothing Shape"
    bl_options = {"REGISTER", "UNDO"}

    shape: bpy.props.EnumProperty(items=[("normal", "Normal", ""), ("fat", "Fat", ""),
                                         ("ripped", "Muscle", "")])

    @classmethod
    def poll(cls, context):
        return context.mode == "OBJECT" and gtasa_data.asset_type(context) == "clothing"

    def execute(self, context):
        shapes = clothing.shapes(context.scene)
        if any(len(objects) != 1 for objects in shapes.values()):
            self.report({"ERROR"}, "Prepare exactly one mesh for each body shape first")
            return {"CANCELLED"}
        clothing_view.restore(context)
        target = shapes[self.shape][0]
        if target.hide_viewport or target.hide_select or target.name not in context.view_layer.objects:
            self.report({"ERROR"}, "Enable the shape in this view layer before editing")
            return {"CANCELLED"}
        for obj in context.selected_objects:
            obj.select_set(False)
        for objects in shapes.values():
            obj = objects[0]
            obj.hide_set(obj != target)
        target.select_set(True)
        context.view_layer.objects.active = target
        return {"FINISHED"}


def register():
    bpy.utils.register_class(GTASA_OT_prepare_clothing)
    bpy.utils.register_class(GTASA_OT_edit_clothing_shape)


def unregister():
    bpy.utils.unregister_class(GTASA_OT_edit_clothing_shape)
    bpy.utils.unregister_class(GTASA_OT_prepare_clothing)
