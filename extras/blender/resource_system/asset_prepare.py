import os

import bpy
from mathutils import Matrix

from . import clothing_source, dictionary_images, geometry, gtasa_data, schema, templates, vehicle_members
from . import upgrade_setup


def copy_geometry(scene, source, origin, category):
    obj = source.copy()
    scene.collection.objects.link(obj)
    obj.data = source.data.copy()
    geometry.bake(obj.data, origin.inverted() @ source.matrix_world)
    obj.parent = None
    obj.parent_type = "OBJECT"
    obj.parent_bone = ""
    obj.matrix_parent_inverse = Matrix.Identity(4)
    obj.delta_location = (0, 0, 0)
    obj.delta_rotation_euler = (0, 0, 0)
    obj.delta_rotation_quaternion = (1, 0, 0, 0)
    obj.delta_scale = (1, 1, 1)
    obj.matrix_basis = Matrix.Identity(4)
    obj.hide_viewport = obj.hide_render = obj.hide_select = False
    obj.hide_set(False)
    old = gtasa_data.read(source) or {}
    values = {}
    if category == "vehicles/upgrades":
        for key in ("state", "lod"):
            value = vehicle_members.effective(source, key, None)
            if value is not None:
                values[key] = value
    if category == "weapons" and old.get("role") in ("muzzleFlash", "spinningBarrel", "jetpackNozzle"):
        values["role"] = old["role"]
        if "side" in old:
            values["side"] = old["side"]
    if values:
        gtasa_data.write(obj, values)
    elif gtasa_data.KEY in obj:
        del obj[gtasa_data.KEY]
    if clothing_source.CACHE in obj.data:
        del obj.data[clothing_source.CACHE]
    if dictionary_images.CACHE in obj:
        del obj[dictionary_images.CACHE]
    return obj


def add_icon(root, model_name, path):
    path = bpy.path.abspath(path)
    if not os.path.isfile(path) or not path.lower().endswith(".png"):
        raise ValueError("Choose an existing PNG for the weapon HUD icon")
    with open(path, "rb") as stream:
        if stream.read(8) != b"\x89PNG\r\n\x1a\n":
            raise ValueError("The weapon icon must contain PNG data")
    image = bpy.data.images.load(path, check_existing=False)
    image.name = model_name + "icon"
    if image.size[0] <= 0 or image.size[1] <= 0:
        raise ValueError("The weapon icon PNG could not be decoded")
    image.pack()
    image.use_fake_user = True
    dictionary_images.note(root, image, model_name + "icon")
    gtasa_data.put(root, ("textures",), {model_name + "icon": {
        "compression": "bc2", "mipmaps": False, "filter": "nearest"}})


def prepare(context, objects, name, category, settings=None, icon=""):
    if category not in ("weapons", "vehicles/upgrades"):
        raise ValueError("Choose a weapon or vehicle upgrade resource")
    name = templates.model_name(name, category)
    sources = [obj for obj in objects if obj.type == "MESH"]
    if not sources:
        raise ValueError("Select your own unskinned render meshes")
    for obj in sources:
        vehicle_members.check_mesh(context.scene, obj)
    values = {"role": "root", "drawDistance": 100.}
    if category == "vehicles/upgrades":
        upgrade_setup.validate(settings or {})
        values.update(settings or {})
        if any(vehicle_members.effective(obj, "state", None) == "damaged" for obj in sources):
            values["flags"] = ["damageable"]
    previous = context.scene
    previous_category = context.window_manager.gtasa_category
    before = templates.snapshot()
    origin = Matrix.Translation(context.scene.cursor.location)
    try:
        scene = bpy.data.scenes.new(name)
        context.window.scene = scene
        root = bpy.data.objects.new(name, None)
        scene.collection.objects.link(root)
        gtasa_data.write(root, values)
        copies = [copy_geometry(scene, obj, origin, category) for obj in sources]
        for obj in copies:
            obj.parent = root
        if category == "weapons" and icon:
            add_icon(root, name, icon)
        context.window_manager.gtasa_category = category
        copies[0].select_set(True)
        context.view_layer.objects.active = copies[0]
        context.view_layer.update()
        return scene
    except Exception:
        templates.rollback(context, previous, previous_category, before)
        raise


class GTASA_OT_prepare_weapon(bpy.types.Operator):
    """Prepare selected weapon geometry in a separate resource scene"""
    bl_idname = "gtasa.prepare_weapon"
    bl_label = "Prepare Weapon Model"
    bl_options = {"REGISTER", "UNDO"}

    model_name: bpy.props.StringProperty(name="Model name", default="own_weapon")
    icon: bpy.props.StringProperty(name="HUD icon PNG", subtype="FILE_PATH")

    @classmethod
    def poll(cls, context):
        return context.window is not None and context.mode == "OBJECT" and bool(context.selected_objects)

    def invoke(self, context, event):
        return context.window_manager.invoke_props_dialog(self)

    def execute(self, context):
        try:
            prepare(context, context.selected_objects, self.model_name, "weapons", icon=self.icon)
        except Exception as error:
            self.report({"ERROR"}, str(error))
            return {"CANCELLED"}
        self.report({"INFO"}, "Weapon scene prepared with cursor origin at zero; export "
                    "under weapons. Weapon behaviour and HUD textures still need authoring")
        return {"FINISHED"}


class GTASA_OT_prepare_upgrade(bpy.types.Operator):
    """Prepare selected tuning geometry with slot, fitment and garage data"""
    bl_idname = "gtasa.prepare_upgrade"
    bl_label = "Prepare Tuning Part"
    bl_options = {"REGISTER", "UNDO"}

    model_name: bpy.props.StringProperty(name="Model name", default="own_upgrade")
    slot: bpy.props.EnumProperty(name="Slot", items=[(value, value, "") for value in
                                                    schema.enum_values(schema.definition("upgradeSlot"))])
    vehicles: bpy.props.StringProperty(name="Vehicle paths", description="One logical vehicle path per line")
    wheel_set: bpy.props.IntProperty(name="Wheel set", default=0, min=0, max=3)
    sold: bpy.props.BoolProperty(name="Sell in garages", default=True)
    price: bpy.props.IntProperty(name="Price", default=1000, min=0, max=1000000)
    garage: bpy.props.EnumProperty(name="Garage", items=[(value, value, "") for value in
                                                        schema.enum_values(schema.definition("upgradeGarage"))])
    display_name: bpy.props.StringProperty(name="Display name", default="Own tuning part", maxlen=40)

    @classmethod
    def poll(cls, context):
        return context.window is not None and context.mode == "OBJECT" and bool(context.selected_objects)

    def invoke(self, context, event):
        return context.window_manager.invoke_props_dialog(self, width=440)

    def draw(self, context):
        for key in ("model_name", "slot"):
            self.layout.prop(self, key)
        self.layout.prop(self, "wheel_set" if self.slot == "wheel" else "vehicles")
        self.layout.prop(self, "sold")
        if self.sold:
            for key in ("price", "garage", "display_name"):
                self.layout.prop(self, key)
        self.layout.label(text="The 3D cursor becomes the part origin")

    def execute(self, context):
        values = {"slot": self.slot}
        if self.slot == "wheel":
            values["wheelSets"] = [{"set": self.wheel_set}]
        else:
            values["vehicles"] = list(dict.fromkeys(line.strip() for line in self.vehicles.splitlines() if line.strip()))
        if self.sold:
            values["shop"] = {"price": self.price, "garages": [self.garage], "name": self.display_name}
        try:
            prepare(context, context.selected_objects, self.model_name, "vehicles/upgrades", values)
        except Exception as error:
            self.report({"ERROR"}, str(error))
            return {"CANCELLED"}
        self.report({"INFO"}, "Tuning scene prepared; export under vehicles/upgrades and "
                    "validate vehicle fitment, mounts and shop entry against your game")
        return {"FINISHED"}


def register():
    bpy.utils.register_class(GTASA_OT_prepare_weapon)
    bpy.utils.register_class(GTASA_OT_prepare_upgrade)


def unregister():
    bpy.utils.unregister_class(GTASA_OT_prepare_upgrade)
    bpy.utils.unregister_class(GTASA_OT_prepare_weapon)
