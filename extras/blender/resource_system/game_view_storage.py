"""Keep temporary game-view geometry and paint out of saved Blender files."""

import bpy
from bpy.app.handlers import persistent

from . import game_view

_saving = None


@persistent
def _load_pre(_):
    global _saving
    game_view.restore(bpy.context)
    _saving = None


@persistent
def _save_pre(_):
    global _saving
    record = game_view.state()
    _saving = (record["scene"], record["viewLayer"]) if record else None
    game_view.restore(bpy.context)


@persistent
def _save_post(_):
    global _saving
    saving, _saving = _saving, None
    if saving is None:
        return
    scene = bpy.data.scenes.get(saving[0])
    layer = scene.view_layers.get(saving[1]) if scene else None
    if layer is not None:
        with bpy.context.temp_override(scene=scene, view_layer=layer):
            game_view.apply(bpy.context)


def register():
    bpy.app.handlers.load_pre.append(_load_pre)
    bpy.app.handlers.save_pre.append(_save_pre)
    bpy.app.handlers.save_post.append(_save_post)
    if hasattr(bpy.app.handlers, "save_post_fail"):
        bpy.app.handlers.save_post_fail.append(_save_post)


def unregister():
    _load_pre(None)
    bpy.app.handlers.load_pre.remove(_load_pre)
    bpy.app.handlers.save_pre.remove(_save_pre)
    bpy.app.handlers.save_post.remove(_save_post)
    if hasattr(bpy.app.handlers, "save_post_fail"):
        bpy.app.handlers.save_post_fail.remove(_save_post)
