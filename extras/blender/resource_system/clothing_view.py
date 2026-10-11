# Temporary clothing geometry; authored meshes and exported GLBs stay intact.

import json

import bpy
from bpy.app.handlers import persistent

from . import clothing, clothing_texture, game_view

_saving_mode = "OFF"

def ratios(fat, muscle):
    # CClothesBuilder::CreateSkinnedClump: fat starts contributing above 200.
    f = min(1.0, max(0.0, (fat - 200.0) / 800.0))
    m = min(1.0, max(0.0, muscle / 1000.0))
    if f + m >= 1.0:
        return 0.0, f / (f + m), m / (f + m)
    return 1.0 - f - m, f, m


def state(context=None):
    wm = (context or bpy.context).window_manager
    text = getattr(wm, "gtasa_clothing_view_state", "")
    return json.loads(text) if text else {}


def copies():
    record = state()
    names = set(record.get("copies", ()))
    collection = bpy.data.collections.get(record.get("collection", ""))
    if collection is not None:
        names.update(obj.name for obj in collection.objects if obj.get("gtasa_preview_copy"))
    return names


def restore(context):
    record = state(context)
    for name in copies():
        obj = bpy.data.objects.get(name)
        if obj is not None:
            mesh = obj.data
            bpy.data.objects.remove(obj, do_unlink=True)
            if mesh.users == 0:
                bpy.data.meshes.remove(mesh)
    collection = bpy.data.collections.get(record.get("collection", ""))
    if collection is not None:
        bpy.data.collections.remove(collection)
    clothing_texture.cleanup(record)
    scene = bpy.data.scenes.get(record.get("scene", ""))
    layer = scene.view_layers.get(record.get("layer", "")) if scene else None
    if layer is not None:
        for entry in record.get("hidden", ()):
            obj = next((obj for obj in layer.objects if obj is not None and
                        obj.session_uid == entry["uid"]), None)
            if obj is not None:
                obj.hide_set(entry["hidden"], view_layer=layer)
    context.window_manager.gtasa_clothing_view_state = ""


def _blend_uvs(copy, objects, ids, weights):
    for layer_index, target in enumerate(copy.data.uv_layers):
        if any(len(obj.data.uv_layers) <= layer_index for obj in objects):
            continue
        tables = []
        for obj, indices in zip(objects, ids):
            table = {}
            uv = obj.data.uv_layers[layer_index]
            for loop in obj.data.loops:
                table.setdefault(indices[loop.vertex_index], uv.data[loop.index].uv.copy())
            tables.append(table)
        for loop in copy.data.loops:
            index = ids[0][loop.vertex_index]
            target.data[loop.index].uv = sum((table[index] * weight for table, weight in zip(tables, weights)),
                                           tables[0][index] * 0)


def apply(context, mode):
    restore(context)
    if mode == "OFF":
        return
    game_view.restore(context)
    findings = clothing.check(context.scene)
    errors = [subject + ": " + message for level, subject, message in findings if level == "ERROR"]
    if errors:
        raise ValueError(errors[0])
    objects = [clothing.shapes(context.scene)[shape][0] for shape in clothing.SHAPES]
    context.view_layer.update()
    if any(obj.name not in context.view_layer.objects for obj in objects):
        raise ValueError("all body shapes must belong to the active view layer")
    record = {"scene": context.scene.name, "layer": context.view_layer.name,
              "mode": mode, "hidden": [{"uid": o.session_uid, "hidden": o.hide_get()}
                                         for o in objects], "copies": []}
    context.window_manager.gtasa_clothing_view_state = json.dumps(record)
    try:
        normal = objects[0] if mode == "BLEND" else objects[clothing.SHAPES.index(mode)]
        copy = normal.copy()
        copy.data = normal.data.copy()
        copy["gtasa_preview_copy"] = True
        copy.hide_viewport = False
        collection = bpy.data.collections.new("GTA SA clothing preview")
        context.scene.collection.children.link(collection)
        record.update(collection=collection.name, copies=[copy.name])
        collection.objects.link(copy)
        context.window_manager.gtasa_clothing_view_state = json.dumps(record)
        ids = [clothing._vertex_ids(obj, []) for obj in objects]
        points = []
        for obj, indices in zip(objects, ids):
            table = {}
            for index, vertex in zip(indices, obj.data.vertices):
                table.setdefault(index, vertex.co.copy())
            points.append(table)
        wm = context.window_manager
        weights = ratios(wm.gtasa_clothing_fat, wm.gtasa_clothing_muscle) if mode == "BLEND" else tuple(
            float(shape == mode) for shape in clothing.SHAPES)
        selected_ids = ids[0] if mode == "BLEND" else ids[clothing.SHAPES.index(mode)]
        for vertex, index in zip(copy.data.vertices, selected_ids):
            vertex.co = sum((table[index] * weight for table, weight in zip(points, weights)),
                            points[0][index] * 0)
        copy.data.update()
        if mode == "BLEND":
            _blend_uvs(copy, objects, ids, weights)
        record.update(clothing_texture.apply(copy, context, weights))
        context.window_manager.gtasa_clothing_view_state = json.dumps(record)
        copy.hide_set(False)
        for obj in objects:
            obj.hide_set(True)
    except Exception:
        restore(context)
        raise


def suspend(context):
    record = state(context)
    mode = record.get("mode", "OFF") if record.get("scene") == context.scene.name else "OFF"
    restore(context)
    return mode


def resume(context, mode):
    if mode != "OFF":
        try:
            apply(context, mode)
        except ValueError:
            pass  # An import may replace the three meshes; leave the view off.


def _update(self, context):
    record = state(context)
    if record.get("scene") == context.scene.name and record.get("mode", "OFF") != "OFF":
        resume(context, record["mode"])


class GTASA_OT_clothing_view(bpy.types.Operator):
    bl_idname = "gtasa.clothing_view"
    bl_label = "Preview Clothing"
    mode: bpy.props.EnumProperty(items=[("OFF", "Off", "Restore visibility")] +
                                [(s, s.title(), "Show this body shape") for s in clothing.SHAPES] +
                                [("BLEND", "Blend", "Blend using game fat and muscle stats")])

    @classmethod
    def poll(cls, context):
        return context.mode == "OBJECT"

    def execute(self, context):
        try:
            apply(context, self.mode)
        except ValueError as error:
            self.report({"ERROR"}, str(error))
            return {"CANCELLED"}
        return {"FINISHED"}


@persistent
def _load_pre(_):
    restore(bpy.context)


@persistent
def _save_pre(_):
    global _saving_mode
    _saving_mode = suspend(bpy.context)


@persistent
def _save_post(_):
    global _saving_mode
    resume(bpy.context, _saving_mode)
    _saving_mode = "OFF"


def register():
    bpy.types.WindowManager.gtasa_clothing_view_state = bpy.props.StringProperty(options={"HIDDEN"})
    bpy.types.WindowManager.gtasa_clothing_fat = bpy.props.FloatProperty(
        name="Fat", min=0, max=1000, default=200, update=_update)
    bpy.types.WindowManager.gtasa_clothing_muscle = bpy.props.FloatProperty(
        name="Muscle", min=0, max=1000, default=0, update=_update)
    for key, label in (("texture", "Normal dictionary"), ("fat_texture", "Fat dictionary"),
                       ("muscle_texture", "Muscle dictionary")):
        setattr(bpy.types.WindowManager, "gtasa_clothing_" + key, bpy.props.StringProperty(
            name=label, subtype="DIR_PATH", update=_update,
            description="Folder of PNG textures; Fat/Muscle use Normal when empty. Never exported"))
    bpy.utils.register_class(GTASA_OT_clothing_view)
    bpy.app.handlers.load_pre.append(_load_pre)
    bpy.app.handlers.save_pre.append(_save_pre)
    bpy.app.handlers.save_post.append(_save_post)
    if hasattr(bpy.app.handlers, "save_post_fail"):
        bpy.app.handlers.save_post_fail.append(_save_post)


def unregister():
    restore(bpy.context)
    bpy.app.handlers.load_pre.remove(_load_pre)
    bpy.app.handlers.save_pre.remove(_save_pre)
    bpy.app.handlers.save_post.remove(_save_post)
    if hasattr(bpy.app.handlers, "save_post_fail"):
        bpy.app.handlers.save_post_fail.remove(_save_post)
    bpy.utils.unregister_class(GTASA_OT_clothing_view)
    for name in ("gtasa_clothing_view_state", "gtasa_clothing_fat", "gtasa_clothing_muscle",
                 "gtasa_clothing_texture", "gtasa_clothing_fat_texture", "gtasa_clothing_muscle_texture"):
        delattr(bpy.types.WindowManager, name)
