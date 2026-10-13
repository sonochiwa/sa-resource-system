# Rigid accessories use the ped's existing bind space and one stock bone.

import math

import bpy
from mathutils import Matrix

from . import gtasa_data, ped_parts


def references(scene):
    return [obj for obj in ped_parts.parts(scene)
            if ped_parts.armature(obj) is not None]


def _prepare(plans, reference):
    prepared = []
    try:
        for obj, bake in plans:
            mesh = obj.data.copy()
            prepared.append((obj, mesh))
            mesh.transform(bake)
            if bake.determinant() < 0:
                mesh.flip_normals()
            values = gtasa_data.read(mesh) or {}
            settings = gtasa_data.read(reference.data) or {}
            for key in ("normals", "lit"):
                values[key] = settings.get(key, True)
            gtasa_data.write(mesh, values)
    except Exception:
        for _, mesh in prepared:
            bpy.data.meshes.remove(mesh)
        raise
    return prepared


def _attach(obj, mesh, reference, rig, bone):
    obj.data = mesh
    obj.parent = reference.parent
    obj.parent_type = reference.parent_type
    obj.parent_bone = reference.parent_bone
    obj.matrix_parent_inverse = reference.matrix_parent_inverse.copy()
    obj.matrix_basis = reference.matrix_basis.copy()
    modifier = obj.modifiers.new("Ped accessory", "ARMATURE")
    modifier.object = rig
    group = obj.vertex_groups.new(name=bone.name)
    group.add(list(range(len(mesh.vertices))), 1.0, "REPLACE")


def _apply(prepared, reference, rig, bone):
    originals = [(obj, obj.data, obj.parent, obj.parent_type, obj.parent_bone,
                  obj.matrix_parent_inverse.copy(), obj.matrix_basis.copy(),
                  set(obj.modifiers), set(obj.vertex_groups)) for obj, _ in prepared]
    try:
        for obj, mesh in prepared:
            _attach(obj, mesh, reference, rig, bone)
    except Exception:
        for obj, data, parent, parent_type, parent_bone, inverse, basis, modifiers, groups in originals:
            for modifier in list(obj.modifiers):
                if modifier not in modifiers:
                    obj.modifiers.remove(modifier)
            for group in list(obj.vertex_groups):
                if group not in groups:
                    obj.vertex_groups.remove(group)
            obj.data = data
            obj.parent = parent
            obj.parent_type = parent_type
            obj.parent_bone = parent_bone
            obj.matrix_parent_inverse = inverse
            obj.matrix_basis = basis
        for _, mesh in prepared:
            bpy.data.meshes.remove(mesh)
        raise


def bind(scene, objects, rig_name, bone_name):
    rig = scene.objects.get(rig_name)
    if rig is None or rig.type != "ARMATURE":
        raise ValueError("choose a skeleton in this scene")
    ids = [gtasa_data.get(bone, ("boneId",)) for bone in rig.data.bones]
    if (len(ids) != 32 or any(type(value) is not int for value in ids)
            or set(ids) != ped_parts.STOCK_BONE_IDS):
        raise ValueError("the skeleton needs the 32 stock boneId values")
    if sum(bone.parent is None for bone in rig.data.bones) != 1:
        raise ValueError("the skeleton needs one root bone")
    bone = rig.data.bones.get(bone_name)
    if bone is None:
        raise ValueError("choose a bone from the selected skeleton")
    identity = Matrix.Identity(4)
    if any(abs(b.matrix_basis[row][col] - identity[row][col]) > 1e-5
           for b in rig.pose.bones for row in range(4) for col in range(4)):
        raise ValueError("reset the skeleton pose before binding an accessory")
    candidates = [obj for obj in references(scene) if ped_parts.armature(obj) == rig]
    if not candidates:
        raise ValueError("the skeleton needs an existing ped mesh as its bind-space reference")
    reference = candidates[0]
    if any(ped_parts.bone_parent(obj, rig) != ped_parts.bone_parent(reference, rig)
           or any(abs(obj.matrix_world[row][col] - reference.matrix_world[row][col]) > 1e-5
                  for row in range(4) for col in range(4)) for obj in candidates):
        raise ValueError("existing ped parts must use the same bind space")
    settings = gtasa_data.read(reference.data) or {}
    for obj in candidates:
        data = gtasa_data.read(obj.data) or {}
        if any(data.get(key, True) != settings.get(key, True) for key in ("normals", "lit")):
            raise ValueError("existing ped parts must use matching normals and lit settings")
        if any(abs(obj.matrix_local[row][col] - identity[row][col]) > 1e-5
               for row in range(4) for col in range(4)):
            raise ValueError("apply mesh transforms on existing ped parts before binding")
    try:
        inverse = reference.matrix_world.inverted()
    except ValueError:
        raise ValueError("the reference mesh has a singular transform") from None
    allowed = set(ped_parts.parts(scene))
    targets = [obj for obj in objects if obj.type == "MESH"]
    if not targets:
        raise ValueError("select an unskinned accessory mesh")
    plans = []
    for obj in targets:
        if obj.library or obj.override_library:
            raise ValueError(obj.name + ": make the accessory object local before binding")
        if obj not in allowed:
            raise ValueError(obj.name + ": select an ordinary ped mesh, not a helper or effect")
        if obj.modifiers or obj.constraints or obj.animation_data or obj.data.shape_keys:
            raise ValueError(obj.name + ": apply modifiers and remove animation or constraints first")
        if any(group.name in rig.data.bones for group in obj.vertex_groups):
            raise ValueError(obj.name + ": existing bone groups are preserved; select an unskinned mesh")
        if not obj.data.vertices:
            raise ValueError(obj.name + ": the accessory has no vertices")
        bake = inverse @ obj.matrix_world
        if any(not math.isfinite(value) for vertex in obj.data.vertices for value in bake @ vertex.co):
            raise ValueError(obj.name + ": transformed vertex coordinates are not finite")
        plans.append((obj, bake))
    prepared = _prepare(plans, reference)
    _apply(prepared, reference, rig, bone)
    return len(prepared)


class GTASA_OT_bind_ped_accessory(bpy.types.Operator):
    """Bind selected unskinned meshes rigidly to one bone without moving their geometry"""
    bl_idname = "gtasa.bind_ped_accessory"
    bl_label = "Bind Rigid Accessory"
    bl_options = {"REGISTER", "UNDO"}

    rig: bpy.props.StringProperty(name="Skeleton")
    bone: bpy.props.StringProperty(name="Bone")

    @classmethod
    def poll(cls, context):
        return context.mode == "OBJECT" and gtasa_data.asset_type(context) == "ped"

    def invoke(self, context, event):
        rigs = {ped_parts.armature(obj) for obj in references(context.scene)}
        if len(rigs) == 1:
            rig = next(iter(rigs))
            self.rig = rig.name
            heads = [bone.name for bone in rig.data.bones if gtasa_data.get(bone, ("boneId",)) == 5]
            self.bone = heads[0] if len(heads) == 1 else ""
        return context.window_manager.invoke_props_dialog(self)

    def draw(self, context):
        self.layout.prop_search(self, "rig", context.scene, "objects")
        rig = context.scene.objects.get(self.rig)
        if rig is not None and rig.type == "ARMATURE":
            self.layout.prop_search(self, "bone", rig.data, "bones")
        else:
            self.layout.prop(self, "bone")

    def execute(self, context):
        context.view_layer.update()
        try:
            count = bind(context.scene, context.selected_objects, self.rig, self.bone)
        except Exception as error:
            self.report({"ERROR"}, str(error))
            return {"CANCELLED"}
        self.report({"INFO"}, "bound %d rigid accessories to %s; check and export the ped" % (count, self.bone))
        return {"FINISHED"}


def register():
    bpy.utils.register_class(GTASA_OT_bind_ped_accessory)


def unregister():
    bpy.utils.unregister_class(GTASA_OT_bind_ped_accessory)
