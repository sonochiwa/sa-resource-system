import os
import re
import struct

import bpy
from bpy_extras.io_utils import ImportHelper

from . import glb_file
from . import gtasa_data
from . import schema


def model_name(value, category):
    limit = 15 if category == "anims" else 21 if category == "objects" else 23
    reserved = re.fullmatch(r"CON|PRN|AUX|NUL|COM[1-9]|LPT[1-9]",
                            value.split(".", 1)[0], re.IGNORECASE)
    if (not value or len(value) > limit or re.search(r'[\s<>:"/\\|?*,]', value)
            or value in (".", "..") or value.endswith(".") or reserved):
        raise ValueError("Use a model name of at most %d characters without spaces or "
                         "path separators" % limit)
    return value


def reference(path):
    category = schema.category_of_path(path)
    if category is None:
        raise ValueError("Choose a GLB inside a Resource System category folder")
    try:
        document, _ = glb_file.read(path)
    except (struct.error, ValueError, UnicodeError) as error:
        raise ValueError("Cannot read the reference GLB: " + str(error)) from error
    if not isinstance(document, dict) or not isinstance(document.get("nodes"), list):
        raise ValueError("The reference needs a GLB document with nodes")
    roots = []
    for node in document["nodes"]:
        extras = node.get("extras", {}) if isinstance(node, dict) else None
        data = extras.get("gtasa", {}) if isinstance(extras, dict) else None
        if not isinstance(data, dict):
            raise ValueError("Reference node extras.gtasa must be an object")
        if data.get("role") == "root":
            roots.append(data)
    if len(roots) != 1:
        raise ValueError("The reference must have exactly one resource root")
    return category, schema.asset_type(category, roots[0])


def logical_path(path, category):
    segments = path.replace("\\", "/").split("/")
    parts = category.split("/")
    for start in range(len(segments) - len(parts) - 1, -1, -1):
        if [s.lower() for s in segments[start:start + len(parts)]] == parts:
            return "/".join(segments[start:]).rsplit(".", 1)[0].lower()
    raise ValueError("Reference category not found")


def snapshot():
    names = ("objects", "meshes", "armatures", "materials", "images", "actions",
             "collections", "cameras", "lights", "node_groups", "scenes")
    return {name: {item.as_pointer() for item in getattr(bpy.data, name)} for name in names}


def import_reference(path):
    return bpy.ops.import_scene.gtasa_glb(filepath=path)


def rollback(context, previous, category, before):
    context.window.scene = previous
    context.window_manager.gtasa_category = category
    for name in ("objects", "scenes", "collections", "meshes", "armatures",
                 "materials", "actions", "cameras", "lights", "node_groups", "images"):
        collection = getattr(bpy.data, name)
        for item in list(collection):
            if item.as_pointer() not in before[name]:
                collection.remove(item, do_unlink=True)


def create(context, name, path="", new_identity=True):
    category, type_name = reference(path) if path else ("objects", "object")
    if new_identity and path and category in ("clothes/models", "anims", "cutscene/models"):
        raise ValueError("For clothes, animations and cutscene models, keep the existing "
                         "identity and export to the original logical path")
    name = model_name(name if new_identity or not path else
                      os.path.splitext(os.path.basename(path))[0], category)
    previous = context.scene
    old_category = context.window_manager.gtasa_category
    before = snapshot()
    try:
        scene = bpy.data.scenes.new(name)
        context.window.scene = scene
        if path:
            result = import_reference(path)
            if "FINISHED" not in result:
                raise ValueError("Reference import did not finish")
            roots = [obj for obj in scene.objects
                     if gtasa_data.get(obj, ("role",)) == "root"]
            if len(roots) != 1:
                raise ValueError("The imported reference must have exactly one resource root")
            root = roots[0]
            data = gtasa_data.read(root)
            if new_identity:
                data.pop("legacyId", None)
                if type_name == "vehicle":
                    data["basedOn"] = logical_path(path, category)
            gtasa_data.write(root, data)
            root.name = name
        else:
            root = bpy.data.objects.new(name, None)
            scene.collection.objects.link(root)
            gtasa_data.write(root, {"role": "root", "drawDistance": 120.0})
            make_box(scene, root)
        context.window_manager.gtasa_category = category
        for obj in scene.objects:
            obj.select_set(False)
        root.select_set(True)
        context.view_layer.objects.active = root
        return scene
    except Exception:
        rollback(context, previous, old_category, before)
        raise


def make_box(scene, root):
    mesh = bpy.data.meshes.new("resource_box")
    mesh.from_pydata([(-.5, -.5, 0), (.5, -.5, 0), (.5, .5, 0), (-.5, .5, 0),
                     (-.5, -.5, 1), (.5, -.5, 1), (.5, .5, 1), (-.5, .5, 1)], [],
                    [(0, 3, 2, 1), (4, 5, 6, 7), (0, 1, 5, 4),
                     (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7)])
    body = bpy.data.objects.new("body", mesh)
    scene.collection.objects.link(body)
    body.parent = root
    material = bpy.data.materials.new("resource_material")
    material.use_nodes = True
    material.node_tree.nodes.get("Principled BSDF").inputs["Base Color"].default_value = (
        .4, .4, .4, 1)
    mesh.materials.append(material)
    collision = bpy.data.objects.new("collision", None)
    scene.collection.objects.link(collision)
    collision.parent = root
    collision.location.z = .5
    gtasa_data.write(collision, {"collision": {"shape": "box", "size": [1., 1., 1.]}})


class GTASA_OT_new_object(bpy.types.Operator):
    """Create an isolated resource scene with an editable box and collision"""
    bl_idname = "gtasa.new_object"
    bl_label = "New World Object"
    bl_options = {"REGISTER", "UNDO"}

    model_name: bpy.props.StringProperty(name="Model name", default="new_object")

    @classmethod
    def poll(cls, context):
        return context.window is not None and context.mode == "OBJECT"

    def invoke(self, context, event):
        return context.window_manager.invoke_props_dialog(self)

    def execute(self, context):
        try:
            create(context, self.model_name)
        except (ValueError, RuntimeError, OSError) as error:
            self.report({"ERROR"}, str(error))
            return {"CANCELLED"}
        self.report({"INFO"}, "New scene prepared; edit the mesh and collision, then "
                    "export under objects/<model>.glb and validate")
        return {"FINISHED"}


class GTASA_OT_reference_template(bpy.types.Operator, ImportHelper):
    """Start an isolated resource scene from your own converted GLB"""
    bl_idname = "gtasa.reference_template"
    bl_label = "Create from Reference GLB"
    bl_options = {"REGISTER", "UNDO"}

    filename_ext = ".glb"
    filter_glob: bpy.props.StringProperty(default="*.glb", options={"HIDDEN"})
    model_name: bpy.props.StringProperty(name="New model name", default="new_model")
    new_identity: bpy.props.BoolProperty(
        name="Create a new model", default=True,
        description="Remove the requested model ID; vehicles retain the reference "
                    "as basedOn. Turn off for replacements, CJ clothes and animations")

    @classmethod
    def poll(cls, context):
        return context.window is not None and context.mode == "OBJECT"

    def execute(self, context):
        try:
            create(context, self.model_name, self.filepath, self.new_identity)
        except (ValueError, RuntimeError, OSError, KeyError, TypeError) as error:
            self.report({"ERROR"}, str(error))
            return {"CANCELLED"}
        self.report({"INFO"}, "Reference imported into its own scene; edit the resource, "
                    "export to the same category and validate against your game")
        return {"FINISHED"}


def register():
    bpy.utils.register_class(GTASA_OT_new_object)
    bpy.utils.register_class(GTASA_OT_reference_template)


def unregister():
    bpy.utils.unregister_class(GTASA_OT_reference_template)
    bpy.utils.unregister_class(GTASA_OT_new_object)
