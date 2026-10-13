import math

import bpy
from bpy_extras.io_utils import ImportHelper
from mathutils import Matrix, Quaternion, Vector

from . import glb_file, gtasa_data, ped_parts, schema


def node_matrix(node):
    if "matrix" in node:
        values = node["matrix"]
        return Matrix([values[i:i + 4] for i in range(0, 16, 4)]).transposed()
    x, y, z, w = node.get("rotation", (0, 0, 0, 1))
    return Matrix.LocRotScale(Vector(node.get("translation", (0, 0, 0))),
                             Quaternion((w, x, y, z)), Vector(node.get("scale", (1, 1, 1))))


def reference(path):
    if schema.category_of_path(path) != "peds":
        raise ValueError("choose a reference GLB from a peds folder")
    document, _ = glb_file.read(path)
    nodes = document.get("nodes", [])
    roots = [node for node in nodes if node.get("extras", {}).get("gtasa", {}).get("role") == "root"]
    joints = [node for node in nodes if "boneId" in node.get("extras", {}).get("gtasa", {})]
    ids = [node["extras"]["gtasa"]["boneId"] for node in joints]
    if (len(roots) != 1 or len(ids) != 32 or any(type(i) is not int for i in ids)
            or set(ids) != ped_parts.STOCK_BONE_IDS or len(document.get("skins", [])) != 1):
        raise ValueError("choose a converted stock ped GLB with one root, one skin and 32 bone IDs")
    skin_joints = document["skins"][0].get("joints", [])
    expected = {i for i, node in enumerate(nodes) if "boneId" in node.get("extras", {}).get("gtasa", {})}
    if len(skin_joints) != 32 or any(type(i) is not int for i in skin_joints) or set(skin_joints) != expected:
        raise ValueError("the reference skin must use exactly its 32 tagged joints")
    root = next(node for node in joints if node["extras"]["gtasa"]["boneId"] == 0)
    if nodes.index(root) not in roots[0].get("children", []):
        raise ValueError("the reference's bone 0 must be directly below its asset root")
    matrix = node_matrix(root)
    if any(not math.isfinite(v) for row in matrix for v in row) or abs(matrix.determinant()) < 1e-8:
        raise ValueError("the reference root transform must be finite and invertible")
    return (roots[0]["extras"]["gtasa"],
            {node["extras"]["gtasa"]["boneId"]: node["extras"]["gtasa"] for node in joints}, matrix)


def selected_rig(context):
    obj = context.active_object
    return obj if obj and obj.type == "ARMATURE" else ped_parts.armature(obj) if obj else None


def source(context, rig):
    if rig is None or rig.type != "ARMATURE":
        raise ValueError("select the imported DragonFF skeleton or one of its skinned meshes")
    if rig.library or rig.override_library or rig.data.library or len(rig.users_scene) != 1:
        raise ValueError("make the skeleton local before preparing it")
    ids = [bone.get("bone_id") for bone in rig.data.bones]
    if (len(ids) != 32 or any(type(i) is not int for i in ids) or set(ids) != ped_parts.STOCK_BONE_IDS):
        raise ValueError("the imported skeleton needs exactly the 32 stock DragonFF bone_id values")
    if any(gtasa_data.has(bone, ("boneId",)) for bone in rig.data.bones) or gtasa_data.KEY in rig:
        raise ValueError("this skeleton already has Resource System data; import a fresh DFF")
    roots = [bone for bone in rig.data.bones if bone.parent is None]
    if len(roots) != 1 or roots[0]["bone_id"] != 0:
        raise ValueError("bone 0 must be the only root bone")
    identity = Matrix.Identity(4)
    if any(abs(rig.matrix_world[r][c] - identity[r][c]) > 1e-5 for r in range(4) for c in range(4)):
        raise ValueError("apply skeleton object transforms before preparing it")
    if rig.animation_data or rig.constraints or any(b.constraints for b in rig.pose.bones):
        raise ValueError("remove animation and constraints before preparing the skeleton")
    if any(abs(b.matrix_basis[r][c] - identity[r][c]) > 1e-5
           for b in rig.pose.bones for r in range(4) for c in range(4)):
        raise ValueError("reset the skeleton pose before preparing it")
    meshes = ped_parts.parts(context.scene)
    if not meshes or any(ped_parts.armature(obj) != rig for obj in meshes):
        raise ValueError("the scene must contain only this ped's skinned meshes")
    if any(obj != rig and gtasa_data.get(obj, ("role",)) == "root" for obj in context.scene.objects):
        raise ValueError("remove other asset roots from this scene")
    for obj in meshes:
        if (obj.library or obj.override_library or obj.constraints or obj.animation_data
                or obj.data.shape_keys or len(obj.users_scene) != 1):
            raise ValueError(obj.name + ": make the mesh local and remove constraints, animation and shape keys")
        if len(obj.modifiers) != 1 or obj.parent != rig or obj.parent_type != "OBJECT":
            raise ValueError(obj.name + ": keep one Armature modifier and ordinary skeleton parenting")
        if any(abs(obj.matrix_world[r][c] - identity[r][c]) > 1e-5 for r in range(4) for c in range(4)):
            raise ValueError(obj.name + ": apply mesh transforms before preparing the ped")
        if any(not math.isfinite(v) for vertex in obj.data.vertices for v in vertex.co):
            raise ValueError(obj.name + ": mesh coordinates must be finite")
        errors = []
        ped_parts.check_weights(obj, rig, errors)
        if errors:
            raise ValueError(obj.name + ": " + errors[0][2])
    return meshes


def staged_armature(context, rig, matrices, metadata):
    data = rig.data.copy()
    temporary = bpy.data.objects.new("GTA SA skeleton preparation", data)
    context.scene.collection.objects.link(temporary)
    active, selected = context.view_layer.objects.active, list(context.selected_objects)
    try:
        for obj in selected:
            obj.select_set(False)
        temporary.select_set(True)
        context.view_layer.objects.active = temporary
        bpy.ops.object.mode_set(mode="EDIT")
        for bone in data.edit_bones:
            bone.matrix = matrices[bone.name]
        bpy.ops.object.mode_set(mode="OBJECT")
        for bone in data.bones:
            gtasa_data.write(bone, metadata[bone["bone_id"]])
    except Exception:
        if temporary.mode != "OBJECT":
            bpy.ops.object.mode_set(mode="OBJECT")
        bpy.data.objects.remove(temporary, do_unlink=True)
        bpy.data.armatures.remove(data)
        raise
    else:
        bpy.data.objects.remove(temporary, do_unlink=True)
    finally:
        context.view_layer.objects.active = active
        for obj in selected:
            obj.select_set(True)
    return data


def prepare(context, path):
    rig = selected_rig(context)
    context.view_layer.update()
    meshes = source(context, rig)
    asset, metadata, root = reference(path)
    change = Matrix.Rotation(-math.pi / 2, 4, "X")
    matrices = {bone.name: bone.matrix_local @ change.inverted() for bone in rig.data.bones}
    if any(not math.isfinite(v) for matrix in matrices.values() for row in matrix for v in row):
        raise ValueError("the imported bone transforms must be finite")
    root_bone = next(bone for bone in rig.data.bones if bone["bone_id"] == 0)
    delta = (change.inverted() @ root) @ matrices[root_bone.name].inverted()
    matrices = {name: delta @ matrix for name, matrix in matrices.items()}
    copied = []
    armature = None
    try:
        armature = staged_armature(context, rig, matrices, metadata)
        for obj in meshes:
            mesh = obj.data.copy()
            copied.append((obj, obj.data, mesh))
            mesh.transform(delta)
            settings = gtasa_data.read(mesh) or {}
            imported = getattr(obj, "dff", None)
            settings.setdefault("normals", getattr(imported, "export_normals", True))
            settings.setdefault("lit", getattr(imported, "light", True))
            gtasa_data.write(mesh, settings)
        original = rig.data
        rig.data = armature
        for obj, _, mesh in copied:
            obj.data = mesh
        gtasa_data.write(rig, asset)
    except Exception:
        if armature is not None and rig.data == armature:
            rig.data = original
        for obj, previous, mesh in copied:
            obj.data = previous
            bpy.data.meshes.remove(mesh)
        if armature is not None:
            bpy.data.armatures.remove(armature)
        if gtasa_data.KEY in rig:
            del rig[gtasa_data.KEY]
        raise
    context.window_manager.gtasa_category = "peds"
    context.view_layer.update()
    return len(meshes)


class GTASA_OT_prepare_dragonff_ped(bpy.types.Operator, ImportHelper):
    """Prepare an imported DragonFF ped using the chosen GLB's asset data and root basis"""
    bl_idname = "gtasa.prepare_dragonff_ped"
    bl_label = "Prepare DragonFF Ped"
    bl_options = {"REGISTER", "UNDO"}
    filename_ext = ".glb"
    filter_glob: bpy.props.StringProperty(default="*.glb", options={"HIDDEN"})

    @classmethod
    def poll(cls, context):
        return context.mode == "OBJECT" and selected_rig(context) is not None

    def execute(self, context):
        try:
            count = prepare(context, self.filepath)
        except Exception as error:
            self.report({"ERROR"}, str(error))
            return {"CANCELLED"}
        self.report({"INFO"}, "prepared %d ped parts; check materials and textures before exporting" % count)
        return {"FINISHED"}


def register():
    bpy.utils.register_class(GTASA_OT_prepare_dragonff_ped)


def unregister():
    bpy.utils.unregister_class(GTASA_OT_prepare_dragonff_ped)
