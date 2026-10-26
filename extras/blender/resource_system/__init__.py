# Blender tools for the GTA San Andreas Resource System format: import and
# export of format glbs with the glTF options that keep their data, a
# sidebar that edits the extras.gtasa values with the format's enums, a
# view that shows the asset as the game draws it, a scene check for what
# Blender loses, and ResourceConverter validate.

import bpy

from . import checker
from . import clothing_view
from . import clothing_create
from . import game_view
from . import io_ops
from . import panels
from . import ped_accessory
from . import proxies
from . import reference_texture
from . import scene_report
from . import templates
from . import weight_transfer
from . import vehicle_authoring
from . import vehicle_members
from . import asset_prepare
from . import wheel_sets
from . import texture_settings
from . import extra_rules
from . import uv_panels
from . import mesh_indices
from . import placements
from . import vehicle_wheel

bl_info = {
    "name": "GTA SA Resource System",
    "author": "sonochiwa",
    "version": (0, 10, 2),
    "blender": (5, 2, 0),
    "location": "File > Import/Export, 3D Viewport > Sidebar > GTA SA",
    "description": "Edit and export GTA San Andreas Resource System glb models",
    "category": "Import-Export",
}


class GTASA_Preferences(bpy.types.AddonPreferences):
    bl_idname = __package__

    converter_path: bpy.props.StringProperty(
        name="ResourceConverter.exe", subtype="FILE_PATH",
        description="Runs validate on every export when set")
    game_directory: bpy.props.StringProperty(
        name="Game directory", subtype="DIR_PATH",
        description="Game folder with the converted content, so validate resolves base "
                    "textures, IDs and handling lines")

    def draw(self, context):
        self.layout.prop(self, "converter_path")
        self.layout.prop(self, "game_directory")


modules = (proxies, game_view, clothing_view, ped_accessory, templates, clothing_create,
           weight_transfer, vehicle_authoring, vehicle_members, asset_prepare, wheel_sets,
           texture_settings, extra_rules, uv_panels, mesh_indices, placements, vehicle_wheel,
           reference_texture, scene_report, panels, checker, io_ops)


def register():
    bpy.utils.register_class(GTASA_Preferences)
    for module in modules:
        module.register()


def unregister():
    for module in reversed(modules):
        module.unregister()
    bpy.utils.unregister_class(GTASA_Preferences)
