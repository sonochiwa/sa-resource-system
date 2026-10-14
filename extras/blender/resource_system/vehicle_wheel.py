"""Optional vehicle wheel reference editing and checked GLB selection."""

import json

import bpy
from bpy_extras.io_utils import ImportHelper

from . import glb_file, gtasa_data, schema, templates, upgrade_setup

PATH = ('wheels', 'model')


def signature(root):
    return json.dumps([gtasa_data.has(root, PATH), gtasa_data.get(root, PATH)])


def change(root, mode, path=''):
    if gtasa_data.get(root, ('role',)) != 'root' or not gtasa_data.has(root, ('vehicleType',)):
        raise ValueError('Choose a vehicle resource root')
    wheels = gtasa_data.get(root, ('wheels',), {})
    if type(wheels) is not dict:
        raise ValueError('Repair the wheels object before editing its model')
    if mode == 'REFERENCE':
        upgrade_setup.check(path, schema.definition('assetPath'), 'Wheel asset path')
        if not path.lower().startswith('vehicles/upgrades/') or path.lower().endswith('.glb'):
            raise ValueError('Choose a logical wheel upgrade path below vehicles/upgrades/')
        value = path
    elif mode == 'DEFAULT':
        value = None
    elif mode == 'UNSET':
        gtasa_data.remove(root, PATH)
        return
    else:
        raise ValueError('Choose a wheel reference or the default wheel')
    gtasa_data.put(root, PATH, value)


def reference(path):
    category, kind = templates.reference(path)
    if category != 'vehicles/upgrades' or kind != 'upgrade':
        raise ValueError('Choose a wheel GLB below vehicles/upgrades/')
    document, _ = glb_file.read(path)
    root = next(node['extras']['gtasa'] for node in document['nodes']
                if node.get('extras', {}).get('gtasa', {}).get('role') == 'root')
    if root.get('slot') != 'wheel':
        raise ValueError('The selected upgrade must have slot wheel')
    logical = templates.logical_path(path, category)
    upgrade_setup.check(logical, schema.definition('assetPath'), 'Wheel asset path')
    return logical


def resolve(context, target, expected):
    root = context.scene.objects.get(target) if target else gtasa_data.root_object(context)
    if root is None:
        raise ValueError('The vehicle root no longer exists in this scene')
    if expected and signature(root) != expected:
        raise ValueError('Wheel model changed while editing; reopen the dialog')
    return root


class GTASA_OT_vehicle_wheel(bpy.types.Operator):
    """Use a logical wheel upgrade or the vehicle's original mesh"""
    bl_idname = 'gtasa.vehicle_wheel'
    bl_label = 'Vehicle Wheel Model'
    bl_options = {'REGISTER', 'UNDO'}
    mode: bpy.props.EnumProperty(items=[('REFERENCE', 'Wheel upgrade', ''),
        ('DEFAULT', 'Own wheel mesh (null)', ''), ('UNSET', 'Remove override', '')])
    path: bpy.props.StringProperty(name='Logical wheel upgrade path', default='vehicles/upgrades/')
    target: bpy.props.StringProperty(options={'HIDDEN'})
    expected: bpy.props.StringProperty(options={'HIDDEN'})

    def invoke(self, context, event):
        try:
            root = resolve(context, self.target, '')
            self.target, self.expected = root.name, signature(root)
            value = gtasa_data.get(root, PATH)
            if isinstance(value, str):
                self.path = value
        except ValueError as error:
            self.report({'ERROR'}, str(error))
            return {'CANCELLED'}
        return context.window_manager.invoke_props_dialog(self) if self.mode == 'REFERENCE' else self.execute(context)

    def draw(self, context):
        self.layout.prop(self, 'path')
        self.layout.label(text='Logical path without .glb; validate against game content')

    def execute(self, context):
        try:
            change(resolve(context, self.target, self.expected), self.mode, self.path)
        except ValueError as error:
            self.report({'ERROR'}, str(error))
            return {'CANCELLED'}
        return {'FINISHED'}


class GTASA_OT_choose_vehicle_wheel(bpy.types.Operator, ImportHelper):
    """Choose an existing Resource System wheel GLB as the vehicle wheel model"""
    bl_idname = 'gtasa.choose_vehicle_wheel'
    bl_label = 'Choose Wheel GLB'
    bl_options = {'REGISTER', 'UNDO'}
    filename_ext = '.glb'
    filter_glob: bpy.props.StringProperty(default='*.glb', options={'HIDDEN'})
    target: bpy.props.StringProperty(options={'HIDDEN'})
    expected: bpy.props.StringProperty(options={'HIDDEN'})

    def invoke(self, context, event):
        try:
            root = resolve(context, self.target, '')
            self.target, self.expected = root.name, signature(root)
        except ValueError as error:
            self.report({'ERROR'}, str(error))
            return {'CANCELLED'}
        context.window_manager.fileselect_add(self)
        return {'RUNNING_MODAL'}

    def execute(self, context):
        try:
            root = resolve(context, self.target, self.expected)
            change(root, 'REFERENCE', reference(bpy.path.abspath(self.filepath)))
        except (ValueError, OSError) as error:
            self.report({'ERROR'}, str(error))
            return {'CANCELLED'}
        return {'FINISHED'}


def draw(layout, root):
    box = layout.box()
    value = gtasa_data.get(root, PATH)
    text = value if isinstance(value, str) else 'Own wheel mesh (null)' if gtasa_data.has(root, PATH) else 'Default; override absent'
    box.label(text='Wheel model: ' + text)
    if gtasa_data.get(root, ('vehicleType',)) in ('bike', 'bmx'):
        box.label(text='Bike and BMX use the steer angle; this model is unused', icon='INFO')
    op = box.operator('gtasa.choose_vehicle_wheel', icon='FILEBROWSER')
    op.target = root.name
    for mode, text in [('REFERENCE', 'Set Logical Wheel Path'), ('DEFAULT', 'Use Own Wheel Mesh'), ('UNSET', 'Remove Override')]:
        op = box.operator('gtasa.vehicle_wheel', text=text)
        op.mode, op.target = mode, root.name


def register():
    for cls in (GTASA_OT_vehicle_wheel, GTASA_OT_choose_vehicle_wheel):
        bpy.utils.register_class(cls)


def unregister():
    for cls in reversed((GTASA_OT_vehicle_wheel, GTASA_OT_choose_vehicle_wheel)):
        bpy.utils.unregister_class(cls)
