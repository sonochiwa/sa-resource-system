# Import and export of format glbs with the options that keep the format's
# data, and ResourceConverter validate on the result.

import os
import shutil
import subprocess
import tempfile

import bpy
from bpy_extras.io_utils import ExportHelper, ImportHelper

from . import checker
from . import animation_source
from . import clump_source
from . import clump_positions
from . import normal_fans
from . import import_colours
from . import clothing_view
from . import clothing_source
from . import game_view
from . import glb_file
from . import gtasa_data
from . import image_scope
from . import dictionary_images
from . import ped_parts
from . import schema
from . import scene_category
from . import scene_report
from . import skin_weights
from . import settings
from . import shared_faces

GLTF_ADDON = "io_scene_gltf2"
REPORT_TEXT = "GTA SA validate"


def preferences(context):
    return context.preferences.addons[__package__].preferences


def _has_materials(path):
    document, _ = glb_file.read(path)
    return bool(document.get("materials"))


def _remove_dds_images(before):
    """The importer loads the DDS images MSFT_texture_dds names as images of
    their own, which would be exported as extra textures; they are removed,
    and their bytes kept on the PNG image by _note_images."""
    for image in [i for i in bpy.data.images if i.name not in before]:
        packed = image.packed_file
        if ((packed is not None and bytes(packed.data[:4]) == b"DDS ")
                or image.filepath.lower().endswith(".dds")):
            bpy.data.images.remove(image)


def _note_images(path, before):
    """Stores each new image's uri, file hash, first-use sampler and DDS on
    the Blender image, for the export to restore. Returns the counts of
    images noted with a uri and with a DDS."""
    noted = 0
    carried = 0
    by_name = {glb_file.image_name({"name": i.name}): i for i in bpy.data.images
               if i.name not in before}
    for name, uri, digest, sampler, dds, dds_uri in glb_file.image_origins(path):
        image = by_name.get(name)
        if image is None:
            continue
        if uri and digest:
            image[glb_file.URI] = uri
            image[glb_file.SHA256] = digest
            noted += 1
        if sampler:
            image[glb_file.SAMPLER] = sampler
        if dds:
            image[glb_file.DDS] = dds
        if dds_uri:
            image[glb_file.DDS_URI] = dds_uri
        carried += 1 if dds or dds_uri else 0
    return noted, carried


def _dropped_faces(path, meshes_before):
    dropped = []
    for name, triangles in glb_file.triangle_counts(path).items():
        mesh = bpy.data.meshes.get(name)
        if mesh is None or name in meshes_before:
            continue
        if len(mesh.polygons) < triangles:
            dropped.append("%s (%d)" % (name, triangles - len(mesh.polygons)))
    return dropped


class GTASA_OT_import_glb(bpy.types.Operator, ImportHelper):
    """Import a GTA SA Resource System glb with the options that keep its data"""
    bl_idname = "import_scene.gtasa_glb"
    bl_label = "Import GTA SA Resource System (.glb)"
    bl_options = {"REGISTER", "UNDO"}

    filename_ext = ".glb"
    filter_glob: bpy.props.StringProperty(default="*.glb", options={"HIDDEN"})

    def execute(self, context):
        clothing_mode = clothing_view.suspend(context)
        shown = game_view.suspend(context)
        try:
            return self._import(context)
        finally:
            game_view.resume(context, shown)
            clothing_view.resume(context, clothing_mode)

    def _import(self, context):
        options, _ = settings.supported(bpy.ops.import_scene.gltf, settings.IMPORT_OPTIONS)
        if "import_unused_materials" in options:
            options["import_unused_materials"] = _has_materials(self.filepath)
        images_before = {i.name for i in bpy.data.images}
        had_actions = bool(bpy.data.actions)
        was_empty = not context.scene.objects
        meshes_before = {m.name for m in bpy.data.meshes}
        folder = tempfile.mkdtemp(prefix="gtasa_import_")
        try:
            prepared = os.path.join(folder, os.path.basename(self.filepath))
            vertex_mappings = {}
            split = shared_faces.prepare_import(self.filepath, prepared, vertex_mappings)
            path = self.filepath if split is None else prepared
            # Blender's unused-material import also iterates images without
            # checking whether the optional array exists (untextured clothes).
            if options.get("import_unused_materials"):
                document, binary = glb_file.read(path)
                if "images" not in document:
                    document["images"] = []
                    glb_file.write(prepared, document, binary)
                    path = prepared
            if schema.category_of_path(self.filepath) in ("cutscene/models", "peds", "objects"):
                with clump_positions.captured(vertex_mappings) as skin_records, normal_fans.captured(), import_colours.captured():
                    result = bpy.ops.import_scene.gltf(filepath=path, **options)
            else:
                skin_records = []
                with import_colours.captured():
                    result = bpy.ops.import_scene.gltf(filepath=path, **options)
            if "FINISHED" in result and not skin_records:
                skin_records = clump_positions.rigid_record(context.scene, path, vertex_mappings)
            dropped = _dropped_faces(path, meshes_before) if "FINISHED" in result else []
        finally:
            shutil.rmtree(folder, ignore_errors=True)
        if "FINISHED" not in result:
            return result
        _remove_dds_images(images_before)
        noted, carried = _note_images(self.filepath, images_before)
        context.window_manager.gtasa_category = schema.category_of_path(self.filepath) or "NONE"
        if context.window_manager.gtasa_category == "clothes/models":
            clothing_source.note(self.filepath, context.scene, meshes_before)
        if split:
            self.report({"INFO"}, "%d faces that repeat another face's vertices got vertices "
                        "of their own, so Blender keeps them" % split)
        if dropped:
            self.report({"WARNING"}, "Blender dropped faces that reuse another face's "
                        "vertices: " + ", ".join(dropped))
        _, unreadable = gtasa_data.repair_words()
        if context.window_manager.gtasa_category == "anims":
            if not animation_source.note(self.filepath, context.scene, had_actions):
                self.report({"WARNING"}, "Existing actions disable animation source retention; "
                            "import one animation library in a fresh file for unchanged keys")
        category = context.window_manager.gtasa_category
        if category not in ("anims", "clothes/models"):
            export_options, _ = settings.supported(bpy.ops.export_scene.gltf, settings.EXPORT_OPTIONS)
            recorded = clump_source.note(self.filepath, context.scene,
                              lambda path: write_export(context, path, category, export_options),
                              was_empty, skin_records)
            if not recorded:
                self.report({"WARNING"}, "Model source retention disabled; import into an empty scene")
        if unreadable:
            self.report({"WARNING"}, "%d gtasa objects Blender could not store stay as text"
                        % unreadable)
        self.report({"INFO"}, "imported; %d shared textures will be referenced by uri again, "
                    "%d textures keep their DDS while their PNG is unchanged"
                    % (noted, carried))
        return {"FINISHED"}


def _validation_report(code, output):
    text = bpy.data.texts.get(REPORT_TEXT) or bpy.data.texts.new(REPORT_TEXT)
    text.from_string(output)
    return None if code is None else (code, output)


def run_validate(context, path):
    """Runs ResourceConverter validate on a file; returns (exit code, output)
    or None when no converter is configured."""
    prefs = preferences(context)
    if not prefs.converter_path:
        return _validation_report(None, "Validation was not run; set the ResourceConverter "
                                  "path in the add-on preferences.\n")
    exe = bpy.path.abspath(prefs.converter_path)
    if not os.path.isfile(exe):
        return _validation_report(1, "error: ResourceConverter not found: " + exe + "\n")
    command = [exe, "validate", path]
    if prefs.game_directory:
        command += ["--game", bpy.path.abspath(prefs.game_directory)]
    try:
        done = subprocess.run(command, capture_output=True, text=True, errors="replace",
                              creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
    except OSError as error:
        return _validation_report(1, "error: cannot start ResourceConverter: " + str(error) + "\n")
    return _validation_report(done.returncode, done.stdout + done.stderr)


def report_validate(operator, context, path):
    result = run_validate(context, path)
    if result is None:
        operator.report({"INFO"}, "set the ResourceConverter path in the add-on preferences "
                        "to validate")
        return
    code, output = result
    summary = [line for line in output.splitlines() if "asset(s) checked" in line]
    errors = [line.strip() for line in output.splitlines() if line.strip().startswith("error:")]
    level = "INFO" if code == 0 else "ERROR"
    message = summary[-1] if summary else "validate finished"
    if not summary and errors:
        message = errors[0]
    operator.report({level}, message + "; details in the text block '" + REPORT_TEXT + "'")


def write_export(context, path, category, options):
    if context.scene.get('_rs_placement_scene'):
        raise ValueError("Export this placement scene as IPL; export model geometry from its resource scene")
    with dictionary_images.staged(context.scene):
        return _write_export(context, path, category, options)


def _write_export(context, path, category, options):
    animation = animation_source.retained(context.scene) if category == "anims" else None
    # Keep the staging file beside the destination so image URIs retain
    # their base directory and replacement stays on the same filesystem.
    descriptor, staged = tempfile.mkstemp(prefix=".gtasa_export_", suffix=".glb",
                                         dir=os.path.dirname(os.path.abspath(path)))
    os.close(descriptor)
    try:
        if category in ("peds", "clothes/models"):
            with skin_weights.staged(context.scene) as owners:
                result = ped_parts.export_scene(context, staged, options)
                if "FINISHED" in result:
                    skin_weights.restore(staged, owners)
        else:
            result = bpy.ops.export_scene.gltf(filepath=staged, **options)
        if "FINISHED" not in result:
            return result, ((), 0, ())
        scene_category.clean_export(staged)
        noted = {i.name: dict(i.items())
                 for i in bpy.data.images}
        noted.update(dictionary_images.resolve(staged, context.scene))
        restored = glb_file.restore(staged, noted)
        restored = image_scope.trim(staged, context.scene, restored)
        if category == "anims":
            animation_source.restore(staged, animation)
        if clump_source.SOURCE in context.scene:
            clump_source.restore(staged, context.scene,
                lambda path: write_export(context, path, category, options))
        os.replace(staged, path)
        return result, restored
    finally:
        if os.path.exists(staged):
            os.remove(staged)


class GTASA_OT_export_glb(bpy.types.Operator, ExportHelper):
    """Export the scene as a GTA SA Resource System glb and validate it"""
    bl_idname = "export_scene.gtasa_glb"
    bl_label = "Export GTA SA Resource System (.glb)"

    filename_ext = ".glb"
    filter_glob: bpy.props.StringProperty(default="*.glb", options={"HIDDEN"})
    check_first: bpy.props.BoolProperty(name="Check the scene first", default=True)
    validate: bpy.props.BoolProperty(name="Validate after export", default=True)

    def execute(self, context):
        # The game view's copies, hidden objects and paint must not reach
        # the file.
        clothing_mode = clothing_view.suspend(context)
        shown = game_view.suspend(context)
        try:
            return self._export(context)
        finally:
            game_view.resume(context, shown)
            clothing_view.resume(context, clothing_mode)

    def _export(self, context):
        # A glb imported with Blender's own importer keeps the gtasa data
        # that importer could not store as text (repair_words).
        gtasa_data.repair_words()
        from . import uv_editor
        try:
            uv_editor.check_export(context.scene.objects)
        except ValueError as error:
            self.report({"ERROR"}, "export cancelled: " + str(error))
            return {"CANCELLED"}
        category = schema.category_of_path(self.filepath)
        if category:
            context.window_manager.gtasa_category = category
        else:
            self.report({"WARNING"}, "the glb is in no category folder (vehicles, peds, "
                        "objects, ...), so the game does not load it as an asset")
        if self.check_first:
            findings = checker.check_scene(context.scene)
            scene_report.update(context, findings)
            for level, subject, message in findings:
                self.report({"INFO" if level == "INFO" else "WARNING"},
                            level.lower() + ": " + subject + ": " + message)
            if category in ("peds", "clothes/models") and any(level == "ERROR" for level, _, _ in findings):
                self.report({"ERROR"}, "export cancelled; fix the scene errors first")
                return {"CANCELLED"}
        gltf_prefs = context.preferences.addons[GLTF_ADDON].preferences
        # Setting a preference runs its update even when the value stays:
        # the variants one registers its UI classes again, which fails.
        for key, value in settings.GLTF_PREFERENCES.items():
            if hasattr(gltf_prefs, key) and getattr(gltf_prefs, key) != value:
                setattr(gltf_prefs, key, value)
        options, _ = settings.supported(bpy.ops.export_scene.gltf, settings.EXPORT_OPTIONS)
        if (category == "anims" and animation_source.SOURCE in context.scene
                and animation_source.unchanged(context.scene) is None):
            self.report({"WARNING"}, "Animation scene changed; Blender exports its edited "
                        "keys. Compare key counts and native values with ResourceConverter verify")
        try:
            result, (uris, samplers, carried) = write_export(context, self.filepath, category, options)
        except Exception as error:
            self.report({"ERROR"}, "export failed; destination preserved: " + str(error))
            return {"CANCELLED"}
        if "FINISHED" not in result:
            return result
        if (category == "cutscene/models" and clump_source.SOURCE in context.scene
                and not clump_source.original_export(self.filepath, context.scene)):
            self.report({"WARNING"}, "Edited cutscene: compare the "
                        "export with ResourceConverter verify before publishing")
        self.report({"INFO"}, "exported %s; %d textures by uri, %d samplers restored, %d "
                    "textures with their DDS" % (os.path.basename(self.filepath), len(uris),
                                                 samplers, len(carried)))
        if self.validate:
            report_validate(self, context, self.filepath)
        return {"FINISHED"}


class GTASA_OT_validate_file(bpy.types.Operator, ImportHelper):
    """Run ResourceConverter validate on a glb, a texture folder's asset.json, a mod or a zip"""
    bl_idname = "gtasa.validate_file"
    bl_label = "Validate File"

    filter_glob: bpy.props.StringProperty(default="*.glb;*.zip;*.json", options={"HIDDEN"})

    def execute(self, context):
        report_validate(self, context, self.filepath)
        return {"FINISHED"}


def menu_import(self, context):
    self.layout.operator(GTASA_OT_import_glb.bl_idname, text="GTA SA Resource System (.glb)")


def menu_export(self, context):
    self.layout.operator(GTASA_OT_export_glb.bl_idname, text="GTA SA Resource System (.glb)")


classes = (GTASA_OT_import_glb, GTASA_OT_export_glb, GTASA_OT_validate_file)


def register():
    for cls in classes:
        bpy.utils.register_class(cls)
    bpy.types.TOPBAR_MT_file_import.append(menu_import)
    bpy.types.TOPBAR_MT_file_export.append(menu_export)


def unregister():
    bpy.types.TOPBAR_MT_file_export.remove(menu_export)
    bpy.types.TOPBAR_MT_file_import.remove(menu_import)
    for cls in reversed(classes):
        bpy.utils.unregister_class(cls)
