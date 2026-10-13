import textwrap

import bpy

from . import ped_parts
from .diagnostics import Finding, owned

TEXT_NAME = "GTA SA Scene Check"
ICONS = {"ERROR": "ERROR", "WARNING": "ERROR", "INFO": "INFO"}


class GTASA_ReportTarget(bpy.types.PropertyGroup):
    object: bpy.props.PointerProperty(type=bpy.types.Object)


class GTASA_SceneFinding(bpy.types.PropertyGroup):
    level: bpy.props.StringProperty()
    subject: bpy.props.StringProperty()
    message: bpy.props.StringProperty()
    targets: bpy.props.CollectionProperty(type=GTASA_ReportTarget)


def related(scene, subject):
    if subject == scene.name:
        return []
    return [obj for obj in ped_parts.export_objects(scene)
            if obj.name == subject or (obj.data and obj.data.name == subject)
            or any(slot.material and slot.material.name == subject for slot in obj.material_slots)]


def update(context, findings):
    wm = context.window_manager
    wm.gtasa_scene_findings.clear()
    wm.gtasa_report_scene = context.scene
    wm.gtasa_finding_index = 0
    lines = ["Scene: " + context.scene.name, "Run Check Scene again after editing.", ""]
    for finding in findings:
        level, subject, message = finding
        item = wm.gtasa_scene_findings.add()
        item.level, item.subject, item.message = level, subject, message
        targets = finding.targets if isinstance(finding, Finding) else related(context.scene, subject)
        for obj in targets:
            item.targets.add().object = obj
        lines.append("%s: %s: %s" % (level, subject, message))
    if not findings:
        lines.append("No problems found.")
    text = bpy.data.texts.get(TEXT_NAME) or bpy.data.texts.new(TEXT_NAME)
    text.clear()
    text.write("\n".join(lines) + "\n")


class GTASA_OT_select_finding(bpy.types.Operator):
    """Select visible objects associated with the selected scene-check result"""
    bl_idname = "gtasa.select_finding"
    bl_label = "Select Related Objects"
    bl_options = {"UNDO"}

    @classmethod
    def poll(cls, context):
        wm = context.window_manager
        return (context.mode == "OBJECT" and wm.gtasa_report_scene == context.scene
                and 0 <= wm.gtasa_finding_index < len(wm.gtasa_scene_findings))

    def execute(self, context):
        wm = context.window_manager
        item = wm.gtasa_scene_findings[wm.gtasa_finding_index]
        targets = [target.object for target in item.targets if target.object is not None
                   and target.object.name in context.view_layer.objects
                   and target.object.visible_get() and not target.object.hide_select]
        if not targets:
            self.report({"WARNING"}, "no selectable objects remain; check visibility or run Check Scene again")
            return {"CANCELLED"}
        for obj in context.selected_objects:
            obj.select_set(False)
        for obj in targets:
            obj.select_set(True)
        context.view_layer.objects.active = targets[0]
        return {"FINISHED"}


class GTASA_UL_scene_findings(bpy.types.UIList):
    def draw_item(self, context, layout, data, item, icon, active_data, active_propname):
        layout.label(text=item.level + ": " + item.subject, icon=ICONS.get(item.level, "INFO"))


def draw(layout, context):
    wm = context.window_manager
    if wm.gtasa_report_scene is None:
        return
    box = layout.box()
    if wm.gtasa_report_scene != context.scene:
        box.label(text="Results belong to another scene. Run Check Scene.", icon="INFO")
        return
    box.label(text="Last scene check; rerun after editing")
    items = wm.gtasa_scene_findings
    if not items:
        box.label(text="No problems found", icon="CHECKMARK")
        return
    box.template_list("GTASA_UL_scene_findings", "", wm, "gtasa_scene_findings",
                      wm, "gtasa_finding_index", rows=4)
    if 0 <= wm.gtasa_finding_index < len(items):
        item = items[wm.gtasa_finding_index]
        for line in textwrap.wrap(item.message, width=40):
            box.label(text=line)
        if item.targets:
            box.operator("gtasa.select_finding", icon="RESTRICT_SELECT_OFF")
    box.label(text="Full report: " + TEXT_NAME, icon="TEXT")


classes = (GTASA_ReportTarget, GTASA_SceneFinding, GTASA_OT_select_finding, GTASA_UL_scene_findings)


def register():
    for cls in classes:
        bpy.utils.register_class(cls)
    bpy.types.WindowManager.gtasa_scene_findings = bpy.props.CollectionProperty(
        type=GTASA_SceneFinding, options={"SKIP_SAVE"})
    bpy.types.WindowManager.gtasa_finding_index = bpy.props.IntProperty(options={"SKIP_SAVE"})
    bpy.types.WindowManager.gtasa_report_scene = bpy.props.PointerProperty(
        type=bpy.types.Scene, options={"SKIP_SAVE"})


def unregister():
    for name in ("gtasa_report_scene", "gtasa_finding_index", "gtasa_scene_findings"):
        delattr(bpy.types.WindowManager, name)
    for cls in reversed(classes):
        bpy.utils.unregister_class(cls)
