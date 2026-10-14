"""Separate map placement markers and atomic text IPL export."""

import math
import os
import tempfile
from pathlib import Path

import bpy
from bpy_extras.io_utils import ExportHelper, ImportHelper

from . import glb_file, schema, templates


def identity(path):
    category, kind = templates.reference(path)
    if category != "objects" or kind not in schema.OBJECT_TYPES:
        raise ValueError("Choose a world-object GLB below objects/")
    document, _ = glb_file.read(path)
    root = next(node['extras']['gtasa'] for node in document['nodes']
                if node.get('extras', {}).get('gtasa', {}).get('role') == 'root')
    model_id = root.get('legacyId')
    if type(model_id) is not int or not 0 <= model_id <= 19999:
        raise ValueError("Set an explicit legacyId in the object GLB before placing it")
    name = templates.model_name(Path(path).stem, "objects")
    return name, model_id


def add(context, path):
    name, model_id = identity(path)  # Validate before creating anything.
    previous, category = context.scene, context.window_manager.gtasa_category
    cursor = previous.cursor.location.copy()
    before = templates.snapshot()
    try:
        if not previous.get('_rs_placement_scene'):
            context.window.scene = bpy.data.scenes.new('Resource System map placements')
            context.scene['_rs_placement_scene'] = True
            context.scene.cursor.location = cursor
        context.window_manager.gtasa_category = 'NONE'
        marker = bpy.data.objects.new(name + ' placement', None)
        context.scene.collection.objects.link(marker)
        marker.empty_display_type = 'ARROWS'
        marker.show_name = True
        marker.location = cursor
        record = marker.rs_placement
        record.enabled, record.source, record.model_name, record.model_id = True, str(Path(path).resolve()), name, model_id
        for obj in context.scene.objects:
            obj.select_set(False)
        marker.select_set(True)
        context.view_layer.objects.active = marker
        return marker
    except Exception:
        templates.rollback(context, previous, category, before)
        raise


def text(scene):
    markers = sorted((obj for obj in scene.objects if obj.rs_placement.enabled), key=lambda obj: obj.name)
    if not markers:
        raise ValueError("Add a world-object placement first")
    indices = {obj: index for index, obj in enumerate(markers)}
    lines = ['inst']
    for obj in markers:
        record = obj.rs_placement
        name, model_id = identity(bpy.path.abspath(record.source))
        if (name, model_id) != (record.model_name, record.model_id):
            raise ValueError(obj.name + ': source model identity changed; add its marker again')
        if obj.constraints or obj.animation_data:
            raise ValueError(obj.name + ': apply constraints and remove animation before export')
        matrix = obj.matrix_world
        if any(not math.isfinite(value) for row in matrix for value in row):
            raise ValueError(obj.name + ': placement transform must be finite')
        position, rotation, scale = matrix.decompose()
        # IPL has no scale/shear. Comparing the reconstructed rigid matrix also
        # catches parent shear and reflections, which decomposition can hide.
        rigid = rotation.to_matrix().to_4x4()
        rigid.translation = position
        if max(abs(matrix[row][col] - rigid[row][col]) for row in range(4) for col in range(4)) > 1e-5:
            raise ValueError(obj.name + ': IPL supports position and rotation only; scale the resource geometry')
        if record.lod is not None and (record.lod not in indices or record.lod == obj):
            raise ValueError(obj.name + ': LOD must be another placement in this scene')
        visited, other = {obj}, record.lod
        while other is not None:
            if other in visited:
                raise ValueError(obj.name + ': LOD references form a cycle')
            if other not in indices:
                raise ValueError(obj.name + ': LOD target is outside this scene')
            visited.add(other)
            other = other.rs_placement.lod
        # GTA conjugates the IPL quaternion before constructing its matrix.
        rotation.normalize()
        if rotation.w < 0:
            rotation.negate()
        tilt = max(abs(rotation.x), abs(rotation.y))
        if 1e-7 < tilt <= .05:
            raise ValueError(obj.name + ': GTA discards this small IPL tilt; use a Z rotation or bake the tilt into the resource')
        values = (*position, -rotation.x, -rotation.y, -rotation.z, rotation.w)
        formatted = [format(value, '.9g') for value in values]
        lines.append(', '.join([str(model_id), name, str(record.interior), *formatted,
                                str(indices[record.lod] if record.lod else -1)]))
    return '\n'.join(lines + ['end', ''])


def write(scene, path):
    payload = text(scene)
    destination = Path(path)
    if destination.suffix.lower() != '.ipl':
        raise ValueError("Export placements to an .ipl file")
    temporary = None
    try:
        with tempfile.NamedTemporaryFile(mode='w', encoding='ascii', newline='\n',
                dir=destination.parent, prefix='.rs_placement_', suffix='.tmp', delete=False) as stream:
            temporary = stream.name
            stream.write(payload)
        os.replace(temporary, destination)
    finally:
        if temporary and os.path.exists(temporary):
            os.unlink(temporary)


class GTASA_Placement(bpy.types.PropertyGroup):
    enabled: bpy.props.BoolProperty(default=False)
    source: bpy.props.StringProperty(subtype='FILE_PATH')
    model_name: bpy.props.StringProperty()
    model_id: bpy.props.IntProperty()
    interior: bpy.props.IntProperty(name='Interior', min=0, max=255)
    lod: bpy.props.PointerProperty(name='LOD placement', type=bpy.types.Object,
        poll=lambda self, obj: obj.rs_placement.enabled)


class GTASA_OT_add_placement(bpy.types.Operator, ImportHelper):
    """Add an independent placement marker for an exported world resource"""
    bl_idname = 'gtasa.add_placement'
    bl_label = 'Add World Object Placement'
    bl_options = {'REGISTER', 'UNDO'}
    filename_ext = '.glb'
    filter_glob: bpy.props.StringProperty(default='*.glb', options={'HIDDEN'})

    @classmethod
    def poll(cls, context):
        return context.window is not None and context.mode == 'OBJECT'

    def execute(self, context):
        try:
            add(context, bpy.path.abspath(self.filepath))
        except Exception as error:
            self.report({'ERROR'}, str(error))
            return {'CANCELLED'}
        return {'FINISHED'}


class GTASA_OT_export_placements(bpy.types.Operator, ExportHelper):
    """Export all placement markers in this scene in deterministic name order"""
    bl_idname = 'gtasa.export_placements'
    bl_label = 'Export Map Placements (.ipl)'
    filename_ext = '.ipl'
    filter_glob: bpy.props.StringProperty(default='*.ipl', options={'HIDDEN'})

    def execute(self, context):
        try:
            write(context.scene, bpy.path.abspath(self.filepath))
        except Exception as error:
            self.report({'ERROR'}, str(error))
            return {'CANCELLED'}
        self.report({'INFO'}, 'IPL exported; register its logical path in your mod maps/gta.dat')
        return {'FINISHED'}


def draw(layout, context):
    layout.operator('gtasa.add_placement', icon='EMPTY_ARROWS')
    if not context.scene.get('_rs_placement_scene'):
        return
    layout.label(text='Placement markers use GTA world coordinates')
    obj = context.object
    if obj is not None and obj.rs_placement.enabled:
        record = obj.rs_placement
        layout.label(text=record.model_name + ' / ID ' + str(record.model_id))
        layout.prop(record, 'interior')
        layout.prop(record, 'lod')
        layout.prop(obj, 'location')
        layout.prop(obj, 'rotation_euler')
    layout.operator('gtasa.export_placements', icon='EXPORT')


def register():
    for cls in (GTASA_Placement, GTASA_OT_add_placement, GTASA_OT_export_placements):
        bpy.utils.register_class(cls)
    bpy.types.Object.rs_placement = bpy.props.PointerProperty(type=GTASA_Placement)


def unregister():
    del bpy.types.Object.rs_placement
    for cls in reversed((GTASA_Placement, GTASA_OT_add_placement, GTASA_OT_export_placements)):
        bpy.utils.unregister_class(cls)
