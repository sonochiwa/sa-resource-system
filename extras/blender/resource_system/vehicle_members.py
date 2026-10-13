import math

import bpy
from mathutils import Matrix

from . import geometry, gtasa_data, ped_parts, vehicle_authoring, weight_transfer


def part(context, obj, table):
    root = gtasa_data.root_object(context)
    if obj is None or not vehicle_authoring.within(obj, root):
        raise ValueError("Choose a part inside this vehicle's hierarchy")
    while obj and obj != root:
        values = gtasa_data.read(obj) or {}
        if "role" in values:
            matches = [entry for entry in table["entries"] if entry["kind"] in ("part", "extra")
                       and vehicle_authoring.identity(values, entry["kind"]) ==
                       vehicle_authoring.identity(entry["data"], entry["kind"])]
            if len(matches) == 1:
                return obj, matches[0]
            raise ValueError("Use a part pivot, not a dummy, tuning mount or unknown role")
        obj = obj.parent
    raise ValueError("Choose a part pivot below the vehicle root")


def check_mesh(scene, obj):
    if obj.type != "MESH" or obj not in ped_parts.parts(scene):
        raise ValueError(obj.name + ": choose an ordinary mesh, not collision or a helper")
    if obj.library or obj.override_library:
        raise ValueError(obj.name + ": make the object local first")
    if gtasa_data.KEY in obj and gtasa_data.read(obj) is None:
        raise ValueError(obj.name + ": repair the node's GTA data before editing it")
    if obj.modifiers or obj.constraints or obj.animation_data or obj.data.shape_keys:
        raise ValueError(obj.name + ": apply modifiers and remove animation, constraints and shape keys first")
    if not obj.data.polygons or any(not math.isfinite(value) for vertex in obj.data.vertices for value in vertex.co):
        raise ValueError(obj.name + ": use a mesh with faces and finite coordinates")


def snapshot(obj):
    return (obj.parent, obj.parent_type, obj.parent_bone, obj.matrix_parent_inverse.copy(),
            {key: tuple(getattr(obj, key)) for key in weight_transfer.TRANSFORM_FIELDS},
            gtasa_data.read(obj), gtasa_data.KEY in obj)


def restore(obj, saved):
    parent, parent_type, bone, inverse, transform, values, had_data = saved
    obj.parent, obj.parent_type, obj.parent_bone = parent, parent_type, bone
    obj.matrix_parent_inverse = inverse
    for key, value in transform.items():
        setattr(obj, key, value)
    if had_data:
        gtasa_data.write(obj, values)
    elif gtasa_data.KEY in obj:
        del obj[gtasa_data.KEY]


def attach_one(obj, mesh, pivot, values):
    obj.data = mesh
    obj.parent = pivot
    obj.parent_type = "OBJECT"
    obj.parent_bone = ""
    obj.matrix_parent_inverse = Matrix.Identity(4)
    obj.delta_location = (0, 0, 0)
    obj.delta_rotation_euler = (0, 0, 0)
    obj.delta_rotation_quaternion = (1, 0, 0, 0)
    obj.delta_scale = (1, 1, 1)
    obj.matrix_basis = Matrix.Identity(4)
    if values:
        gtasa_data.write(obj, values)
    elif gtasa_data.KEY in obj:
        del obj[gtasa_data.KEY]


def attach(context, objects, pivot_name, state="KEEP", lod="KEEP"):
    table = vehicle_authoring.description(context)
    pivot, entry = part(context, context.scene.objects.get(pivot_name), table)
    if state not in ("KEEP", "ok", "damaged") or lod not in ("KEEP", "FULL", "vlo"):
        raise ValueError("Choose a supported member state and detail level")
    if state != "KEEP" and not entry.get("damageable"):
        raise ValueError("The vehicle class does not damage this part")
    context.view_layer.update()
    try:
        inverse = pivot.matrix_world.inverted()
    except ValueError as error:
        raise ValueError("The part pivot must have an invertible transform") from error
    plans = []
    targets = set(objects)
    for obj in objects:
        if obj == pivot or obj.type != "MESH":
            continue
        check_mesh(context.scene, obj)
        values = gtasa_data.read(obj) or {}
        if any(key in values for key in ("role", "boneId", "bodyShape")):
            raise ValueError(obj.name + ": select a mesh member without a component or skeleton role")
        if vehicle_authoring.within(pivot, obj):
            raise ValueError("A member cannot contain its own part pivot")
        if state != "KEEP":
            values["state"] = state
        if lod == "vlo":
            values["lod"] = lod
        elif lod == "FULL":
            values.pop("lod", None)
        bake = inverse @ obj.matrix_world
        if any(not math.isfinite(value) for vertex in obj.data.vertices for value in bake @ vertex.co):
            raise ValueError(obj.name + ": transformed geometry must be finite")
        children = [(child, child.matrix_parent_inverse.copy()) for child in obj.children
                    if child not in targets]
        if any(child.parent_type != "OBJECT" or child.constraints or child.animation_data
               for child, _ in children):
            raise ValueError(obj.name + ": detach constrained, animated or vertex-parented children first")
        child_transforms = [(child, saved, bake @ saved) for child, saved in children]
        plans.append((obj, bake, values, obj.data, snapshot(obj), child_transforms))
    if not plans:
        raise ValueError("Select at least one mesh member to attach")
    prepared = []
    try:
        for obj, bake, values, original, saved, children in plans:
            mesh = obj.data.copy()
            prepared.append((obj, mesh, original, saved, children))
            geometry.bake(mesh, bake)
            attach_one(obj, mesh, pivot, values)
            for child, _, corrected in children:
                child.matrix_parent_inverse = corrected
        context.view_layer.update()
    except Exception:
        for obj, mesh, original, saved, children in prepared:
            obj.data = original
            restore(obj, saved)
            for child, inverse, _ in children:
                child.matrix_parent_inverse = inverse
            bpy.data.meshes.remove(mesh)
        context.view_layer.update()
        raise
    return len(plans)


def effective(obj, key, stop):
    while obj and obj != stop:
        value = gtasa_data.get(obj, (key,))
        if value is not None:
            return value
        obj = obj.parent
    return None


def has_damaged(context, source, entry, table):
    root = gtasa_data.root_object(context)
    for obj in ped_parts.parts(context.scene):
        if obj == source or not vehicle_authoring.within(obj, root):
            continue
        try:
            _, other = part(context, obj, table)
        except ValueError:
            continue
        if (other["key"] == entry["key"] and effective(obj, "state", root) == "damaged"
                and effective(obj, "lod", root) == effective(source, "lod", root)):
            return True
    return False


def copy_mesh(source):
    return source.data.copy()


def damage_pair(context, objects):
    table = vehicle_authoring.description(context)
    sources = [obj for obj in objects if obj.type == "MESH"]
    if not sources:
        raise ValueError("Select at least one intact vehicle mesh")
    for obj in sources:
        check_mesh(context.scene, obj)
        _, entry = part(context, obj, table)
        if not entry.get("damageable"):
            raise ValueError(obj.name + ": this class does not damage its part")
        if effective(obj, "state", gtasa_data.root_object(context)) == "damaged":
            raise ValueError(obj.name + ": select the intact mesh, not its damaged variant")
        if has_damaged(context, obj, entry, table):
            raise ValueError(obj.name + ": this part already has damaged geometry at this detail level; edit it")
    before = [(obj, gtasa_data.read(obj), gtasa_data.KEY in obj, obj.hide_get()) for obj in sources]
    created = []
    try:
        for source in sources:
            obj = source.copy()
            created.append((obj, None))
            mesh = copy_mesh(source)
            obj.data = mesh
            created[-1] = (obj, mesh)
            context.scene.collection.objects.link(obj)
            obj.name = source.name[:19] + "_dam"
            obj.hide_viewport = False
            obj.hide_render = False
            obj.hide_select = False
            obj.hide_set(False)
            values = gtasa_data.read(source) or {}
            values["state"] = "ok"
            gtasa_data.write(source, values)
            values["state"] = "damaged"
            gtasa_data.write(obj, values)
        copies = {source: pair[0] for source, pair in zip(sources, created)}
        for source, obj in copies.items():
            if source.parent in copies:
                obj.parent = copies[source.parent]
            source.hide_set(True)
        context.view_layer.update()
    except Exception:
        for obj, mesh in created:
            bpy.data.objects.remove(obj, do_unlink=True)
            if mesh is not None:
                bpy.data.meshes.remove(mesh)
        for obj, values, had_data, hidden in before:
            if had_data:
                gtasa_data.write(obj, values)
            elif gtasa_data.KEY in obj:
                del obj[gtasa_data.KEY]
            obj.hide_set(hidden)
        raise
    return [obj for obj, _ in created]


class GTASA_OT_attach_vehicle_members(bpy.types.Operator):
    """Attach selected mesh members to a vehicle pivot without moving their geometry"""
    bl_idname = "gtasa.attach_vehicle_members"
    bl_label = "Attach Vehicle Meshes"
    bl_options = {"REGISTER", "UNDO"}

    pivot: bpy.props.StringProperty(name="Part pivot")
    state: bpy.props.EnumProperty(name="State", items=[("KEEP", "Keep settings", ""),
                                                       ("ok", "Intact", ""), ("damaged", "Damaged", "")])
    lod: bpy.props.EnumProperty(name="Detail", items=[("KEEP", "Keep settings", ""),
                                                      ("FULL", "Full detail", ""), ("vlo", "Low detail", "")])

    @classmethod
    def poll(cls, context):
        return context.mode == "OBJECT" and gtasa_data.asset_type(context) == "vehicle"

    def invoke(self, context, event):
        if context.object:
            self.pivot = context.object.name
        return context.window_manager.invoke_props_dialog(self)

    def draw(self, context):
        self.layout.prop_search(self, "pivot", context.scene, "objects")
        self.layout.prop(self, "state")
        self.layout.prop(self, "lod")

    def execute(self, context):
        try:
            count = attach(context, context.selected_objects, self.pivot, self.state, self.lod)
        except Exception as error:
            self.report({"ERROR"}, str(error))
            return {"CANCELLED"}
        self.report({"INFO"}, "Attached %d mesh members; check and validate the vehicle" % count)
        return {"FINISHED"}


class GTASA_OT_vehicle_damage_pair(bpy.types.Operator):
    """Prepare editable damaged geometry while retaining the intact version"""
    bl_idname = "gtasa.vehicle_damage_pair"
    bl_label = "Create Damaged Variants"
    bl_options = {"REGISTER", "UNDO"}

    @classmethod
    def poll(cls, context):
        return context.mode == "OBJECT" and gtasa_data.asset_type(context) == "vehicle"

    def execute(self, context):
        try:
            copies = damage_pair(context, context.selected_objects)
        except Exception as error:
            self.report({"ERROR"}, str(error))
            return {"CANCELLED"}
        for obj in context.selected_objects:
            obj.select_set(False)
        for obj in copies:
            obj.select_set(True)
        context.view_layer.objects.active = copies[0]
        self.report({"INFO"}, "Damaged geometry copied; reshape it and validate. Materials remain shared")
        return {"FINISHED"}


def register():
    bpy.utils.register_class(GTASA_OT_attach_vehicle_members)
    bpy.utils.register_class(GTASA_OT_vehicle_damage_pair)


def unregister():
    bpy.utils.unregister_class(GTASA_OT_vehicle_damage_pair)
    bpy.utils.unregister_class(GTASA_OT_attach_vehicle_members)
