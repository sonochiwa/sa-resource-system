import math

import bpy
from mathutils import Matrix
from mathutils.bvhtree import BVHTree

from . import clothing_create, clothing_source, gtasa_data, ped_accessory, ped_parts

TRANSFORM_FIELDS = ("location", "rotation_euler", "rotation_quaternion", "rotation_axis_angle",
                    "scale", "delta_location", "delta_rotation_euler",
                    "delta_rotation_quaternion", "delta_scale")


def surface(scene, source):
    rig = clothing_create.check_source(scene, source)
    identity = Matrix.Identity(4)
    if any(abs(bone.matrix_basis[row][col] - identity[row][col]) > 1e-5
           for bone in rig.pose.bones for row in range(4) for col in range(4)):
        raise ValueError("Reset the reference skeleton pose before transferring weights")
    source.data.calc_loop_triangles()
    positions = [source.matrix_world @ vertex.co for vertex in source.data.vertices]
    if any(not math.isfinite(value) for point in positions for value in point):
        raise ValueError("Reference surface coordinates must be finite after transforms")
    triangles = [tuple(triangle.vertices) for triangle in source.data.loop_triangles
                 if (positions[triangle.vertices[1]] - positions[triangle.vertices[0]]).cross(
                     positions[triangle.vertices[2]] - positions[triangle.vertices[0]]).length > 1e-10]
    if not triangles:
        raise ValueError("The reference has no non-degenerate surface triangles")
    groups = {group.index: group.name for group in source.vertex_groups if group.name in rig.data.bones}
    weights = [{groups[g.group]: g.weight for g in vertex.groups if g.group in groups and g.weight > 0}
               for vertex in source.data.vertices]
    return rig, positions, triangles, weights, BVHTree.FromPolygons(positions, triangles, all_triangles=True)


def interpolate(point, corners, triangle, weights, max_loss):
    a, b, c = corners
    ab, ac, ap = [tuple(float(value[i]) - float(a[i]) for i in range(3)) for value in (b, c, point)]
    def cross(left, right):
        return (left[1] * right[2] - left[2] * right[1],
                left[2] * right[0] - left[0] * right[2],
                left[0] * right[1] - left[1] * right[0])
    def dot(left, right):
        return math.fsum(x * y for x, y in zip(left, right))
    normal = cross(ab, ac)
    denominator = dot(normal, normal)
    if denominator <= 0:
        raise ValueError("Cannot interpolate a degenerate reference triangle")
    second = dot(cross(ap, ac), normal) / denominator
    third = dot(cross(ab, ap), normal) / denominator
    shares = [max(0., min(1., value)) for value in (1 - second - third, second, third)]
    total = sum(shares)
    values = {}
    for index, share in zip(triangle, shares):
        vertex_total = sum(weights[index].values())
        for name, weight in weights[index].items():
            values[name] = values.get(name, 0.) + weight / vertex_total * share / total
    ordered = sorted(((name, weight) for name, weight in values.items() if weight > 0),
                     key=lambda value: (-value[1], value[0]))
    loss = sum(weight for _, weight in ordered[4:])
    if loss > max_loss + 1e-7:
        raise ValueError("Keeping four influences would discard %.2f%% of a vertex's weight; "
                         "adjust the mesh or reference, or raise Max discarded share" % (loss * 100))
    kept = ordered[:4]
    total = sum(weight for _, weight in kept)
    if not total or not math.isfinite(total):
        raise ValueError("Transferred vertex has no finite positive bone weights")
    return [(name, weight / total) for name, weight in kept], loss, len(ordered) > 4


def plan(scene, objects, source, max_distance, max_loss):
    if not math.isfinite(max_distance) or max_distance <= 0:
        raise ValueError("Max distance must be finite and positive")
    if not math.isfinite(max_loss) or not 0 <= max_loss <= 1:
        raise ValueError("Max discarded share must be between zero and one")
    rig, positions, triangles, weights, tree = surface(scene, source)
    inverse = source.matrix_world.inverted()
    allowed = set(ped_parts.parts(scene))
    targets = [obj for obj in objects if obj != source and obj.type == "MESH"]
    if not targets:
        raise ValueError("Select at least one unskinned target mesh")
    result = []
    stats = {"vertices": 0, "limited_vertices": 0, "max_discarded_share": 0., "max_distance": 0.}
    for obj in targets:
        if obj not in allowed or obj.library or obj.override_library:
            raise ValueError(obj.name + ": choose an ordinary local mesh in this scene")
        if obj.modifiers or obj.constraints or obj.animation_data or obj.data.shape_keys:
            raise ValueError(obj.name + ": apply modifiers and remove shape keys, animation and constraints first")
        if any(group.name in rig.data.bones for group in obj.vertex_groups):
            raise ValueError(obj.name + ": existing bone weights are preserved; choose an unskinned mesh")
        if not obj.data.vertices:
            raise ValueError(obj.name + ": the target has no vertices")
        if (any(not math.isfinite(value) for row in obj.matrix_world for value in row)
                or abs(obj.matrix_world.determinant()) < 1e-12):
            raise ValueError(obj.name + ": target transform must be finite and invertible")
        transferred = []
        for vertex in obj.data.vertices:
            point = obj.matrix_world @ vertex.co
            if any(not math.isfinite(value) for value in point):
                raise ValueError(obj.name + ": transformed vertex coordinates must be finite")
            closest, _, index, distance = tree.find_nearest(point, max_distance)
            if closest is None:
                raise ValueError(obj.name + ": vertex %d is farther than Max distance from the reference" % vertex.index)
            triangle = triangles[index]
            values, loss, limited = interpolate(closest, [positions[i] for i in triangle], triangle, weights, max_loss)
            transferred.append(values)
            stats["vertices"] += 1
            stats["limited_vertices"] += limited
            stats["max_discarded_share"] = max(stats["max_discarded_share"], loss)
            stats["max_distance"] = max(stats["max_distance"], distance)
        result.append((obj, inverse @ obj.matrix_world, transferred))
    return rig, result, stats


def attach(obj, mesh, source, rig, weights):
    obj.data = mesh
    obj.parent = source.parent
    obj.parent_type = source.parent_type
    obj.parent_bone = source.parent_bone
    obj.matrix_parent_inverse = source.matrix_parent_inverse.copy()
    obj.delta_location = (0, 0, 0)
    obj.delta_rotation_euler = (0, 0, 0)
    obj.delta_rotation_quaternion = (1, 0, 0, 0)
    obj.delta_scale = (1, 1, 1)
    obj.matrix_basis = source.matrix_basis.copy()
    modifier = obj.modifiers.new("Transferred skin", "ARMATURE")
    modifier.object = rig
    groups = {}
    for index, values in enumerate(weights):
        for name, weight in values:
            if name not in groups:
                groups[name] = obj.vertex_groups.new(name=name)
            groups[name].add([index], weight, "REPLACE")
    findings = []
    ped_parts.check_weights(obj, rig, findings)
    if any(level == "ERROR" for level, _, _ in findings):
        raise ValueError(obj.name + ": transferred skin failed its weight check")


def apply(prepared, plans, source, rig):
    originals = [(obj, obj.data, obj.parent, obj.parent_type, obj.parent_bone,
                  obj.matrix_parent_inverse.copy(), {key: tuple(getattr(obj, key)) for key in TRANSFORM_FIELDS},
                  set(obj.modifiers), set(obj.vertex_groups)) for obj, _ in prepared]
    try:
        for (obj, mesh), (_, _, weights) in zip(prepared, plans):
            if clothing_source.CACHE in mesh:
                del mesh[clothing_source.CACHE]
            attach(obj, mesh, source, rig, weights)
    except Exception:
        for obj, data, parent, parent_type, bone, inverse, transform, modifiers, groups in originals:
            for modifier in list(obj.modifiers):
                if modifier not in modifiers:
                    obj.modifiers.remove(modifier)
            for group in list(obj.vertex_groups):
                if group not in groups:
                    obj.vertex_groups.remove(group)
            obj.data = data
            obj.parent, obj.parent_type, obj.parent_bone = parent, parent_type, bone
            obj.matrix_parent_inverse = inverse
            for key, value in transform.items():
                setattr(obj, key, value)
        for _, mesh in prepared:
            bpy.data.meshes.remove(mesh)
        raise


def transfer(context, objects, source, max_distance=.25, max_loss=.05):
    context.view_layer.update()
    if source is not None and gtasa_data.asset_type(context) == "ped":
        if any(abs(source.matrix_local[row][col] - Matrix.Identity(4)[row][col]) > 1e-5
               for row in range(4) for col in range(4)):
            raise ValueError("Apply transforms on the ped reference before transferring weights")
    rig, plans, stats = plan(context.scene, objects, source, max_distance, max_loss)
    prepared = ped_accessory._prepare([(obj, bake) for obj, bake, _ in plans], source)
    apply(prepared, plans, source, rig)
    context.view_layer.update()
    return stats


class GTASA_OT_transfer_weights(bpy.types.Operator):
    """Bind selected unskinned meshes using interpolated weights from a reference surface"""
    bl_idname = "gtasa.transfer_weights"
    bl_label = "Transfer Skin Weights"
    bl_options = {"REGISTER", "UNDO"}

    reference: bpy.props.StringProperty(name="Weighted reference mesh")
    max_distance: bpy.props.FloatProperty(name="Max distance", default=.25, min=.00001,
                                         description="Maximum target distance in Blender units from the reference surface")
    max_loss: bpy.props.FloatProperty(name="Max discarded share", default=.05, min=0, max=1,
                                     subtype="FACTOR", description="Reject a vertex if keeping four influences loses more than this share")

    @classmethod
    def poll(cls, context):
        return context.mode == "OBJECT" and bool(context.selected_objects)

    def invoke(self, context, event):
        candidates = ped_accessory.references(context.scene)
        normal = [obj for obj in candidates if gtasa_data.get(obj, ("bodyShape",)) == "normal"]
        if normal or candidates:
            self.reference = (normal or candidates)[0].name
        return context.window_manager.invoke_props_dialog(self)

    def draw(self, context):
        self.layout.prop_search(self, "reference", context.scene, "objects")
        self.layout.prop(self, "max_distance")
        self.layout.prop(self, "max_loss")

    def execute(self, context):
        source = context.scene.objects.get(self.reference)
        try:
            stats = transfer(context, context.selected_objects, source, self.max_distance, self.max_loss)
        except Exception as error:
            self.report({"ERROR"}, str(error))
            return {"CANCELLED"}
        self.report({"INFO"}, "Transferred %d vertices; %d limited to four influences, "
                    "max discarded %.2f%%. Inspect poses and validate before use" %
                    (stats["vertices"], stats["limited_vertices"], stats["max_discarded_share"] * 100))
        return {"FINISHED"}


def register():
    bpy.utils.register_class(GTASA_OT_transfer_weights)


def unregister():
    bpy.utils.unregister_class(GTASA_OT_transfer_weights)
