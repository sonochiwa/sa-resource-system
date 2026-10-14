"""Typed settings for a model's unused dictionary images."""

import json

import bpy

from . import dictionary_images, gtasa_data, schema, upgrade_setup

UNSET = "__unset__"
RAW = "__raw__"


def change(root, action, name, settings=None, image=None):
    if gtasa_data.get(root, ("role",)) != "root":
        raise ValueError("Choose a resource root")
    values = gtasa_data.read(root)
    textures = values.get("textures", {})
    if type(textures) is not dict:
        raise ValueError("textures must be an object")
    if not name or len(name) > 31 or any(ord(char) < 32 or ord(char) > 126 for char in name):
        raise ValueError("Dictionary texture names need 1-31 printable ASCII characters")
    updated = dict(textures)
    if action == "ADD":
        if any(key.casefold() == name.casefold() for key in textures):
            raise ValueError("This dictionary texture already has settings")
    elif action in ("EDIT", "REMOVE"):
        if name not in textures:
            raise ValueError("The dictionary texture settings no longer exist")
    else:
        raise ValueError("Unknown dictionary texture action")
    if action != "REMOVE":
        upgrade_setup.check(settings, schema.definition("textureSettings"), "textures." + name)
        if image is not None and (image.type != "IMAGE" or not image.packed_file or not all(image.size)):
            raise ValueError("Pack a decoded image in Blender before assigning it to the dictionary")
        cache = gtasa_data.as_plain(root.get(dictionary_images.CACHE, {}))
        if image is not None and dictionary_images.UID in image and any(
                key != name and identifier == image[dictionary_images.UID] for key, identifier in cache.items()):
            raise ValueError("This image already has another dictionary name; use an independent image copy")
        updated[name] = settings
    else:
        del updated[name]
    # Validate first, then atomically store root settings and ownership.
    saved = {key: gtasa_data.as_plain(root[key]) for key in root.keys()}
    old_uid = image.get(dictionary_images.UID) if image else None
    old_fake = image.use_fake_user if image else None
    try:
        gtasa_data.put(root, ("textures",), updated)
        if action == "REMOVE" and dictionary_images.CACHE in root:
            cache = gtasa_data.as_plain(root[dictionary_images.CACHE])
            cache.pop(name, None)
            if cache:
                root[dictionary_images.CACHE] = cache
            else:
                del root[dictionary_images.CACHE]
        elif action != "REMOVE" and image is not None:
            dictionary_images.note(root, image, name)
            image.use_fake_user = True
    except Exception:
        for key in list(root.keys()):
            del root[key]
        for key, value in saved.items():
            root[key] = value
        if image is not None:
            image.use_fake_user = old_fake
            if old_uid is None:
                if dictionary_images.UID in image:
                    del image[dictionary_images.UID]
            else:
                image[dictionary_images.UID] = old_uid
        raise


def annotations():
    fields = {}
    for key, rule in schema.properties(schema.definition("textureSettings")).items():
        fields[key + "_set"] = bpy.props.BoolProperty(name="Set " + key)
        names = schema.enum_values(rule)
        if names:
            items = [(name, name, "") for name in names]
            if "anyOf" in rule:
                items.append((RAW, "Stored numeric mode", "Preserve a RenderWare mode without a named equivalent"))
                number = next(option for option in rule["anyOf"] if option.get("type") == "integer")
                fields[key + "_raw"] = bpy.props.IntProperty(name=key + " mode", min=number["minimum"], max=number["maximum"])
            fields[key] = bpy.props.EnumProperty(name=key, items=items, description=rule.get("description", ""))
        elif rule.get("type") == "boolean":
            fields[key] = bpy.props.BoolProperty(name=key, description=rule.get("description", ""))
        else:
            fields[key] = bpy.props.StringProperty(name=key, maxlen=rule.get("maxLength", 255), description=rule.get("description", ""))
    return fields


def load(operator, settings):
    upgrade_setup.check(settings, schema.definition("textureSettings"), "textures")
    for key in schema.properties(schema.definition("textureSettings")):
        setattr(operator, key + "_set", key in settings)
        if key not in settings:
            continue
        value = settings[key]
        if type(value) is int and hasattr(operator, key + "_raw"):
            setattr(operator, key, RAW)
            setattr(operator, key + "_raw", value)
        else:
            setattr(operator, key, value)


def read(operator):
    result = {}
    for key in schema.properties(schema.definition("textureSettings")):
        if getattr(operator, key + "_set"):
            value = getattr(operator, key)
            result[key] = getattr(operator, key + "_raw") if value == RAW else value
    return result


class GTASA_OT_dictionary_texture(bpy.types.Operator):
    """Edit raster settings of an unused image in this model's dictionary"""
    bl_idname = "gtasa.dictionary_texture"
    bl_label = "Dictionary Texture Settings"
    bl_options = {"REGISTER", "UNDO"}
    __annotations__ = annotations()

    action: bpy.props.EnumProperty(items=[(key, key, "") for key in ("ADD", "EDIT", "REMOVE")])
    texture_name: bpy.props.StringProperty(name="Game texture name", maxlen=31)
    image_name: bpy.props.StringProperty(name="Packed Blender image", description="Optional explicit image ownership; leave empty to retain the current binding or name lookup")
    target: bpy.props.StringProperty(options={"HIDDEN"})
    expected: bpy.props.StringProperty(options={"HIDDEN"})

    @classmethod
    def poll(cls, context):
        return gtasa_data.root_object(context) is not None and context.window_manager.gtasa_category != "NONE"

    def invoke(self, context, event):
        root = gtasa_data.root_object(context)
        self.target = root.name
        textures = gtasa_data.get(root, ("textures",), {})
        self.expected = json.dumps(textures, sort_keys=True)
        try:
            if type(textures) is not dict:
                raise ValueError("textures must be an object")
            if self.action == "EDIT":
                if self.texture_name not in textures:
                    raise ValueError("The dictionary texture settings no longer exist")
                load(self, textures[self.texture_name])
        except ValueError as error:
            self.report({"ERROR"}, str(error))
            return {"CANCELLED"}
        if self.action == "REMOVE":
            return self.execute(context)
        return context.window_manager.invoke_props_dialog(self, width=460)

    def draw(self, context):
        row = self.layout.row()
        row.enabled = self.action == "ADD"
        row.prop(self, "texture_name")
        self.layout.prop_search(self, "image_name", bpy.data, "images")
        for key in schema.properties(schema.definition("textureSettings")):
            row = self.layout.row(align=True)
            row.prop(self, key + "_set", text="")
            cell = row.row()
            cell.enabled = getattr(self, key + "_set")
            cell.prop(self, key)
            if getattr(self, key) == RAW:
                cell.prop(self, key + "_raw", text="")
        self.layout.label(text="These settings are for images no material samples")

    def execute(self, context):
        root = context.scene.objects.get(self.target) if self.target else gtasa_data.root_object(context)
        try:
            if root is None:
                raise ValueError("The resource root no longer exists in this scene")
            if self.expected and self.expected != json.dumps(gtasa_data.get(root, ("textures",), {}), sort_keys=True):
                raise ValueError("Texture settings changed while editing; reopen the dialog")
            image = bpy.data.images.get(self.image_name) if self.image_name else None
            if self.image_name and image is None:
                raise ValueError("The assigned Blender image no longer exists")
            change(root, self.action, self.texture_name, read(self), image)
        except ValueError as error:
            self.report({"ERROR"}, str(error))
            return {"CANCELLED"}
        return {"FINISHED"}


def draw(layout, root):
    box = layout.box()
    box.label(text="Dictionary texture settings")
    textures = gtasa_data.get(root, ("textures",), {})
    if type(textures) is not dict:
        box.label(text="Invalid texture settings; repair the custom property", icon="ERROR")
        return
    for name in textures:
        row = box.row(align=True)
        row.label(text=name)
        for action, icon in (("EDIT", "GREASEPENCIL"), ("REMOVE", "X")):
            op = row.operator("gtasa.dictionary_texture", text="", icon=icon)
            op.action, op.texture_name, op.target = action, name, root.name
    op = box.operator("gtasa.dictionary_texture", text="Add Dictionary Texture", icon="ADD")
    op.action, op.target = "ADD", root.name


def register():
    bpy.utils.register_class(GTASA_OT_dictionary_texture)


def unregister():
    bpy.utils.unregister_class(GTASA_OT_dictionary_texture)
