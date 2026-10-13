"""Export failure regression tests with generated geometry, no game files."""

import sys
import importlib
import hashlib
import unittest
import tempfile
from pathlib import Path
from unittest import mock
from types import SimpleNamespace

import bpy

sys.path.insert(0, str(Path(__file__).resolve().parent))
from blender_ped_parts import ADDON_MODULE, PedPartsTests, glb_file, ped_parts
image_merge = importlib.import_module(ADDON_MODULE + ".image_merge")
io_ops = importlib.import_module(ADDON_MODULE + ".io_ops")


class ExportTests(unittest.TestCase):
    setUp = PedPartsTests.setUp
    export = PedPartsTests.export

    def assert_cancelled(self):
        try:
            result = self.export()
        except RuntimeError:
            result = {"CANCELLED"}
        self.assertEqual(result, {"CANCELLED"})
        self.assertEqual(self.path.read_bytes(), b"previous GLB")
        self.assertEqual(list(self.path.parent.glob(".gtasa_export_*")), [])
        self.assertFalse(any(c.name.startswith("GTA SA ped export") for c in bpy.data.collections))

    def test_postprocessing_failure_preserves_previous_file(self):
        self.path.write_bytes(b"previous GLB")
        with mock.patch.object(glb_file, "restore", side_effect=ValueError("broken image metadata")):
            self.assert_cancelled()

    def test_generic_export_failure_preserves_previous_file(self):
        self.path = self.path.parent.parent / "weapons" / "test.glb"
        self.path.parent.mkdir()
        self.path.write_bytes(b"previous GLB")
        with mock.patch.object(glb_file, "restore", side_effect=ValueError("broken image metadata")):
            self.assert_cancelled()

    def test_cancelled_export_preserves_previous_file(self):
        self.path.write_bytes(b"previous GLB")

        def cancel(context, path, options):
            Path(path).write_bytes(b"partial exporter output")
            return {"CANCELLED"}

        with mock.patch.object(ped_parts, "export_scene", side_effect=cancel):
            self.assert_cancelled()

    def test_exporter_exception_preserves_previous_file(self):
        self.path.write_bytes(b"previous GLB")

        def fail(context, path, options):
            Path(path).write_bytes(b"partial exporter output")
            raise RuntimeError("exporter failed")

        with mock.patch.object(ped_parts, "export_scene", side_effect=fail):
            self.assert_cancelled()

    def test_replace_failure_preserves_previous_file(self):
        self.path.write_bytes(b"previous GLB")
        with mock.patch.object(io_ops.os, "replace", side_effect=PermissionError("destination locked")):
            self.assert_cancelled()

    def test_success_replaces_previous_file(self):
        self.path.write_bytes(b"previous GLB")
        self.assertEqual(self.export(), {"FINISHED"})
        document, _ = glb_file.read(str(self.path))
        self.assertEqual(len(document["meshes"]), 2)
        self.assertEqual(list(self.path.parent.glob(".gtasa_export_*")), [])

    def test_failure_does_not_create_new_destination(self):
        with mock.patch.object(glb_file, "restore", side_effect=ValueError("broken image metadata")):
            try:
                result = self.export()
            except RuntimeError:
                result = {"CANCELLED"}
        self.assertEqual(result, {"CANCELLED"})
        self.assertFalse(self.path.exists())
        self.assertEqual(list(self.path.parent.iterdir()), [])

    def _export_shared_texture(self, duplicate=False, suffix=False, nearest=False):
        texture = self.path.parent.parent / "textures" / "shared.png"
        texture.parent.mkdir()
        if suffix:
            other = bpy.data.images.new("shared", width=2, height=2)
            self.addCleanup(lambda: bpy.data.images.remove(other))
        image = bpy.data.images.new("shared", width=2, height=2)
        self.addCleanup(lambda: bpy.data.images.remove(image))
        image.filepath_raw = str(texture)
        image.file_format = "PNG"
        image.save()
        image[glb_file.URI] = "../textures/shared.png"
        image[glb_file.SHA256] = hashlib.sha256(texture.read_bytes()).hexdigest()
        image[glb_file.SAMPLER] = [9729, 9985, 10497, 10497]
        image[glb_file.DDS_URI] = "../textures/shared.dds"
        if duplicate:
            other = bpy.data.images.new("shared", width=2, height=2)
            self.addCleanup(lambda: bpy.data.images.remove(other))
        material = bpy.data.materials.new("shared texture")
        material.use_nodes = True
        node = material.node_tree.nodes.new("ShaderNodeTexImage")
        node.image = image
        if nearest:
            node.interpolation = "Closest"
        material.node_tree.links.new(node.outputs["Color"],
                                     material.node_tree.nodes.get("Principled BSDF").inputs["Base Color"])
        self.parts[0].data.materials.append(material)
        self.assertEqual(self.export(), {"FINISHED"})
        document, _ = glb_file.read(str(self.path))
        self.assertIn("../textures/shared.png", [entry.get("uri") for entry in document["images"]])
        self.assertIn("../textures/shared.dds", [entry.get("uri") for entry in document["images"]])
        self.assertIn(9984 if nearest else 9985,
                      [entry.get("minFilter") for entry in document["samplers"]])
        self.assertTrue((self.path.parent / "../textures/shared.png").is_file())
        self.assertEqual(list(self.path.parent.glob(".gtasa_export_*")), [])

    def test_relative_image_uri_survives_staging(self):
        self._export_shared_texture()

    def test_duplicate_image_name_preserves_origins(self):
        self._export_shared_texture(duplicate=True)

    def test_suffixed_image_preserves_its_own_origins(self):
        self._export_shared_texture(suffix=True)

    def test_changed_interpolation_keeps_exported_filter(self):
        self._export_shared_texture(nearest=True)


class ImageMergeTests(unittest.TestCase):
    def fixture(self, png=b"PNG", dds=b"DDS"):
        binary = b"PNG" + b"DDS" + png + dds
        chunks = [b"PNG", b"DDS", png, dds]
        offset = 0
        views = []
        for chunk in chunks:
            views.append({"buffer": 0, "byteOffset": offset, "byteLength": len(chunk)})
            offset += len(chunk)
        document = {"images": [{"name": "tex", "bufferView": 0, "mimeType": "image/png"},
                               {"name": "tex.dds", "bufferView": 1, "mimeType": "image/vnd-ms.dds"},
                               {"name": "tex.001", "bufferView": 2, "mimeType": "image/png"},
                               {"name": "tex.dds", "bufferView": 3, "mimeType": "image/vnd-ms.dds"}],
                    "bufferViews": views,
                    "textures": [{"source": 0, "extensions": {glb_file.DDS_EXTENSION: {"source": 1}}},
                                 {"source": 2, "extensions": {glb_file.DDS_EXTENSION: {"source": 3}}}],
                    "materials": [{"pbrMetallicRoughness": {"baseColorTexture": {"index": 0}}}]}
        return document, binary

    def test_identical_png_and_dds_remap_both_links(self):
        document, binary = self.fixture()
        self.assertEqual(image_merge.deduplicate(document, binary), 2)
        self.assertEqual(len(document["images"]), 2)
        self.assertEqual(document["textures"][0], document["textures"][1])
        self.assertEqual(glb_file.dds_links(document), {0: 1})

    def test_different_png_bytes_remain_distinct(self):
        document, binary = self.fixture(png=b"different PNG")
        image_merge.deduplicate(document, binary)
        self.assertNotEqual(document["textures"][0]["source"], document["textures"][1]["source"])

    def test_different_dds_bytes_keep_png_sources_distinct(self):
        document, binary = self.fixture(dds=b"different DDS")
        self.assertEqual(image_merge.deduplicate(document, binary), 0)
        self.assertEqual(len(document["images"]), 4)

    def test_different_texture_names_remain_distinct(self):
        document, binary = self.fixture()
        document["images"][2]["name"] = "another texture"
        image_merge.deduplicate(document, binary)
        self.assertNotEqual(document["textures"][0]["source"], document["textures"][1]["source"])

    def test_missing_dds_alternative_keeps_png_sources_distinct(self):
        document, binary = self.fixture()
        document["textures"][1].pop("extensions")
        image_merge.deduplicate(document, binary)
        self.assertNotEqual(document["textures"][0]["source"], document["textures"][1]["source"])
        self.assertNotIn("extensions", document["textures"][1])

    def test_different_explicit_filters_keep_png_sources_distinct(self):
        document, binary = self.fixture()
        document["samplers"] = [{"magFilter": 9728}, {"magFilter": 9729}]
        for index, texture in enumerate(document["textures"]):
            texture["sampler"] = index
        document["materials"].append({"pbrMetallicRoughness": {"baseColorTexture": {"index": 1}}})
        image_merge.deduplicate(document, binary)
        self.assertNotEqual(document["textures"][0]["source"], document["textures"][1]["source"])

    def test_used_copy_wins_over_unused_earlier_copy(self):
        document, binary = self.fixture()
        document["materials"][0]["pbrMetallicRoughness"]["baseColorTexture"]["index"] = 1
        image_merge.deduplicate(document, binary)
        self.assertEqual(document["images"][document["textures"][1]["source"]]["bufferView"], 2)
        self.assertEqual(document["textures"][0], document["textures"][1])

    def test_shared_accessor_storage_remains_valid(self):
        document, binary = self.fixture()
        document["accessors"] = [{"bufferView": 2}]
        image_merge.deduplicate(document, binary)
        self.assertEqual(document["accessors"][0]["bufferView"], 2)
        self.assertEqual(glb_file.view_bytes(document, binary, 2), b"PNG")


class ValidationTests(unittest.TestCase):
    def setUp(self):
        self.folder = tempfile.TemporaryDirectory(prefix="rs_validate_")
        self.addCleanup(self.folder.cleanup)
        self.exe = Path(self.folder.name) / "not-a-converter.exe"
        self.exe.write_text("not executable")
        self.prefs = SimpleNamespace(converter_path=str(self.exe), game_directory="")
        patcher = mock.patch.object(io_ops, "preferences", return_value=self.prefs)
        patcher.start()
        self.addCleanup(patcher.stop)
        self.report = bpy.data.texts.get(io_ops.REPORT_TEXT) or bpy.data.texts.new(io_ops.REPORT_TEXT)
        self.report.from_string("previous successful validation")

    def test_unlaunchable_converter_replaces_old_report(self):
        code, output = io_ops.run_validate(bpy.context, "model.glb")
        self.assertEqual(code, 1)
        self.assertIn("cannot start ResourceConverter", output)
        self.assertEqual(self.report.as_string(), output)

    def test_missing_configured_converter_reports_error(self):
        self.exe.unlink()
        code, output = io_ops.run_validate(bpy.context, "model.glb")
        self.assertEqual(code, 1)
        self.assertIn("not found", output)
        self.assertEqual(self.report.as_string(), output)

    def test_unconfigured_validation_does_not_leave_old_success(self):
        self.prefs.converter_path = ""
        self.assertIsNone(io_ops.run_validate(bpy.context, "model.glb"))
        self.assertNotIn("previous successful", self.report.as_string())

    def test_start_error_is_reported_without_traceback(self):
        messages = []
        operator = SimpleNamespace(report=lambda level, message: messages.append((level, message)))
        io_ops.report_validate(operator, bpy.context, "model.glb")
        self.assertEqual(messages[0][0], {"ERROR"})
        self.assertIn("cannot start ResourceConverter", messages[0][1])

    def test_real_converter_refreshes_success_and_failure(self):
        PedPartsTests.setUp(self)
        self.prefs.converter_path = str(Path(__file__).resolve().parents[1] / "build" / "ResourceConverter.exe")
        self.assertEqual(PedPartsTests.export(self), {"FINISHED"})
        code, output = io_ops.run_validate(bpy.context, str(self.path))
        self.assertEqual(code, 0, output)
        self.assertIn("1 asset(s) checked: 0 error(s)", output)
        self.assertEqual(self.report.as_string(), output)
        self.path.write_bytes(b"broken GLB")
        code, output = io_ops.run_validate(bpy.context, str(self.path))
        self.assertEqual(code, 1, output)
        self.assertNotIn("0 error(s)", output)
        self.assertEqual(self.report.as_string(), output)


scene_report = importlib.import_module(ADDON_MODULE + ".scene_report")


class SceneReportTests(unittest.TestCase):
    setUp = PedPartsTests.setUp

    def report(self, subject):
        scene_report.update(bpy.context, [("ERROR", subject, "repair this mesh")])
        return bpy.context.window_manager.gtasa_scene_findings[0]

    def test_registered_check_records_real_weight_error(self):
        self.parts[0].vertex_groups.clear()
        try:
            bpy.ops.gtasa.check_scene()
        except RuntimeError:
            pass  # Blender reports ERROR findings as an operator exception.
        items = bpy.context.window_manager.gtasa_scene_findings
        self.assertTrue(any(i.level == "ERROR" and "no positive weight" in i.message for i in items))
        self.assertIn("no positive weight", bpy.data.texts[scene_report.TEXT_NAME].as_string())

    def test_select_real_object_and_survive_rename(self):
        obj = self.parts[0]
        self.report(obj.name)
        obj.name = "renamed body"
        self.assertEqual(bpy.ops.gtasa.select_finding(), {"FINISHED"})
        self.assertEqual(list(bpy.context.selected_objects), [obj])
        self.assertEqual(bpy.context.view_layer.objects.active, obj)

    def test_shared_mesh_selects_both_users(self):
        obj = self.parts[0]
        self.parts[1].data = obj.data
        obj.data.name = "shared geometry issue"
        item = self.report(obj.data.name)
        self.assertEqual({target.object for target in item.targets}, set(self.parts))
        self.assertEqual(bpy.ops.gtasa.select_finding(), {"FINISHED"})
        self.assertEqual(set(bpy.context.selected_objects), set(self.parts))

    def test_material_selects_only_current_scene_users(self):
        mat = bpy.data.materials.new("problem material")
        self.parts[0].data.materials.append(mat)
        other = bpy.data.scenes.new("foreign report scene")
        self.addCleanup(lambda: bpy.data.scenes.remove(other))
        obj = bpy.data.objects.new("foreign material user", self.parts[0].data)
        other.collection.objects.link(obj)
        item = self.report(mat.name)
        self.assertEqual([target.object for target in item.targets], [self.parts[0]])

    def test_hidden_target_preserves_selection_and_visibility(self):
        obj = self.parts[0]
        self.report(obj.name)
        obj.hide_set(True)
        selected = set(bpy.context.selected_objects)
        self.assertEqual(bpy.ops.gtasa.select_finding(), {"CANCELLED"})
        self.assertEqual(set(bpy.context.selected_objects), selected)
        self.assertTrue(obj.hide_get())

    def test_deleted_target_does_not_select_name_replacement(self):
        obj = self.parts[0]
        name = obj.name
        self.report(name)
        bpy.data.objects.remove(obj, do_unlink=True)
        replacement = bpy.data.objects.new(name, None)
        self.scene.collection.objects.link(replacement)
        self.assertEqual(bpy.ops.gtasa.select_finding(), {"CANCELLED"})
        self.assertFalse(replacement.select_get())

    def test_other_scene_results_cannot_change_selection(self):
        self.report(self.parts[0].name)
        other = bpy.data.scenes.new("new active report scene")
        self.addCleanup(lambda: bpy.data.scenes.remove(other))
        context = SimpleNamespace(mode="OBJECT", scene=other, window_manager=bpy.context.window_manager)
        self.assertFalse(scene_report.GTASA_OT_select_finding.poll(context))

    def test_fresh_success_clears_old_error_and_text(self):
        self.report(self.parts[0].name)
        scene_report.update(bpy.context, [])
        self.assertFalse(bpy.context.window_manager.gtasa_scene_findings)
        self.assertIn("No problems found", bpy.data.texts[scene_report.TEXT_NAME].as_string())
        self.assertNotIn("repair this mesh", bpy.data.texts[scene_report.TEXT_NAME].as_string())

    def test_export_failure_keeps_destination_and_records_issue(self):
        self.path.write_bytes(b"keep previous export")
        self.parts[0].vertex_groups.clear()
        try:
            result = PedPartsTests.export(self)
        except RuntimeError:
            result = {"CANCELLED"}
        self.assertEqual(result, {"CANCELLED"})
        self.assertEqual(self.path.read_bytes(), b"keep previous export")
        self.assertTrue(any("no positive weight" in i.message
                            for i in bpy.context.window_manager.gtasa_scene_findings))

    def test_material_name_collision_does_not_select_named_object(self):
        material = bpy.data.materials.new(self.parts[1].name)
        self.parts[0].data.materials.append(material)
        gtasa_data = importlib.import_module(ADDON_MODULE + ".gtasa_data")
        gtasa_data.write(material, {"paint": "invalid paint"})
        scene_report.update(bpy.context, importlib.import_module(ADDON_MODULE + ".checker").check_scene(self.scene))
        wm = bpy.context.window_manager
        wm.gtasa_finding_index = next(i for i, f in enumerate(wm.gtasa_scene_findings)
                                     if "invalid paint" in f.message)
        self.assertEqual(bpy.ops.gtasa.select_finding(), {"FINISHED"})
        self.assertEqual(list(bpy.context.selected_objects), [self.parts[0]])

    def test_mesh_name_collision_selects_data_users(self):
        obj = self.parts[0]
        obj.data.name = self.parts[1].name
        gtasa_data = importlib.import_module(ADDON_MODULE + ".gtasa_data")
        gtasa_data.write(obj.data, {"invalid_mesh_key": True})
        scene_report.update(bpy.context, importlib.import_module(ADDON_MODULE + ".checker").check_scene(self.scene))
        wm = bpy.context.window_manager
        wm.gtasa_finding_index = next(i for i, f in enumerate(wm.gtasa_scene_findings)
                                     if "invalid_mesh_key" in f.message)
        self.assertEqual(bpy.ops.gtasa.select_finding(), {"FINISHED"})
        self.assertEqual(list(bpy.context.selected_objects), [obj])

    def test_scene_name_collision_keeps_object_provenance(self):
        obj = self.parts[0]
        obj.name = self.scene.name
        gtasa_data = importlib.import_module(ADDON_MODULE + ".gtasa_data")
        gtasa_data.write(obj, {"invalid_object_key": True})
        scene_report.update(bpy.context, importlib.import_module(ADDON_MODULE + ".checker").check_scene(self.scene))
        wm = bpy.context.window_manager
        wm.gtasa_finding_index = next(i for i, f in enumerate(wm.gtasa_scene_findings)
                                     if "invalid_object_key" in f.message)
        self.assertEqual(bpy.ops.gtasa.select_finding(), {"FINISHED"})
        self.assertEqual(list(bpy.context.selected_objects), [obj])

    def test_nested_image_warning_selects_users_and_skips_foreign_images(self):
        group = bpy.data.node_groups.new("nested texture group", "ShaderNodeTree")
        image = bpy.data.images.new("owned texture name longer than thirty one characters", width=1, height=1)
        self.addCleanup(lambda: bpy.data.images.remove(image))
        group.nodes.new("ShaderNodeTexImage").image = image
        material = bpy.data.materials.new("nested image material")
        material.use_nodes = True
        material.node_tree.nodes.new("ShaderNodeGroup").node_tree = group
        self.parts[0].data.materials.append(material)
        self.parts[1].data.materials.append(material)
        foreign = bpy.data.images.new("foreign texture name longer than thirty one characters", width=1, height=1)
        self.addCleanup(lambda: bpy.data.images.remove(foreign))
        foreign_material = bpy.data.materials.new("foreign image material")
        foreign_material.use_nodes = True
        foreign_material.node_tree.nodes.new("ShaderNodeTexImage").image = foreign
        checker = importlib.import_module(ADDON_MODULE + ".checker")
        findings = checker.check_scene(self.scene)
        self.assertFalse(any(subject == foreign.name for _, subject, _ in findings))
        scene_report.update(bpy.context, findings)
        wm = bpy.context.window_manager
        wm.gtasa_finding_index = next(i for i, f in enumerate(wm.gtasa_scene_findings) if f.subject == image.name)
        self.assertEqual(bpy.ops.gtasa.select_finding(), {"FINISHED"})
        self.assertEqual(set(bpy.context.selected_objects), set(self.parts))

    def test_weight_error_on_object_named_like_scene_selects_object(self):
        obj = self.parts[0]
        obj.name = self.scene.name
        obj.vertex_groups.clear()
        checker = importlib.import_module(ADDON_MODULE + ".checker")
        scene_report.update(bpy.context, checker.check_scene(self.scene))
        wm = bpy.context.window_manager
        wm.gtasa_finding_index = next(i for i, f in enumerate(wm.gtasa_scene_findings)
                                     if "no positive weight" in f.message)
        self.assertEqual(bpy.ops.gtasa.select_finding(), {"FINISHED"})
        self.assertEqual(list(bpy.context.selected_objects), [obj])


dragonff_ped = importlib.import_module(ADDON_MODULE + ".dragonff_ped")
gtasa_data = importlib.import_module(ADDON_MODULE + ".gtasa_data")


class DragonFFPedTests(unittest.TestCase):
    def setUp(self):
        PedPartsTests.setUp(self)
        self.assertEqual(PedPartsTests.export(self), {"FINISHED"})
        self.reference = str(self.path)
        del self.rig[gtasa_data.KEY]
        for bone in self.rig.data.bones:
            bone["bone_id"] = gtasa_data.get(bone, ("boneId",))
            del bone[gtasa_data.KEY]
        bpy.context.view_layer.objects.active = self.rig
        self.old_rig_data = self.rig.data
        self.old_meshes = [obj.data for obj in self.parts]

    def prepare(self):
        return dragonff_ped.prepare(bpy.context, self.reference)

    def assert_unchanged(self):
        self.assertEqual(self.rig.data, self.old_rig_data)
        self.assertEqual([obj.data for obj in self.parts], self.old_meshes)
        self.assertNotIn(gtasa_data.KEY, self.rig)
        self.assertFalse(any(obj.name.startswith("GTA SA skeleton preparation") for obj in bpy.data.objects))

    def test_registered_operator_maps_ids_and_exports_valid_skin(self):
        self.assertEqual(bpy.ops.gtasa.prepare_dragonff_ped(filepath=self.reference), {"FINISHED"})
        self.assertEqual({gtasa_data.get(b, ("boneId",)) for b in self.rig.data.bones}, ped_parts.STOCK_BONE_IDS)
        self.assertTrue(gtasa_data.get(self.rig, ("loadedByName",)))
        self.assertEqual(PedPartsTests.export(self), {"FINISHED"})
        result = io_ops.subprocess.run([str(Path(__file__).resolve().parents[1] / "build/ResourceConverter.exe"),
                                       "validate", self.reference], capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_duplicate_ids_fail_before_changes(self):
        self.rig.data.bones[1]["bone_id"] = self.rig.data.bones[0]["bone_id"]
        with self.assertRaises(ValueError):
            self.prepare()
        self.assert_unchanged()

    def test_reference_with_incomplete_skin_is_rejected(self):
        document, binary = glb_file.read(self.reference)
        document["skins"][0]["joints"].pop()
        glb_file.write(self.reference, document, binary)
        with self.assertRaises(ValueError):
            self.prepare()
        self.assert_unchanged()

    def test_reference_failure_preserves_geometry_and_selection(self):
        selected = set(bpy.context.selected_objects)
        self.reference = str(self.path.parent / "missing.glb")
        with self.assertRaises(OSError):
            self.prepare()
        self.assertEqual(set(bpy.context.selected_objects), selected)
        self.assert_unchanged()

    def test_already_prepared_rig_cannot_flip_twice(self):
        self.prepare()
        matrices = [b.matrix_local.copy() for b in self.rig.data.bones]
        with self.assertRaises(ValueError):
            self.prepare()
        self.assertEqual([b.matrix_local for b in self.rig.data.bones], matrices)

    def test_shared_mesh_and_armature_data_leave_peers_unchanged(self):
        other = bpy.data.objects.new("armature data peer", self.old_rig_data)
        peer = bpy.data.objects.new("mesh data peer", self.old_meshes[0])
        self.prepare()
        self.assertEqual(other.data, self.old_rig_data)
        self.assertEqual(peer.data, self.old_meshes[0])
        self.assertNotEqual(self.rig.data, other.data)
        self.assertNotEqual(self.parts[0].data, peer.data)
        self.assertFalse(any(gtasa_data.has(b, ("boneId",)) for b in other.data.bones))

    def test_mesh_failure_rolls_back_staged_data(self):
        original = gtasa_data.write

        def fail_mesh(datablock, values):
            if isinstance(datablock, bpy.types.Mesh):
                raise RuntimeError("simulated mesh preparation failure")
            return original(datablock, values)

        counts = len(bpy.data.armatures), len(bpy.data.meshes)
        with mock.patch.object(gtasa_data, "write", side_effect=fail_mesh):
            with self.assertRaises(RuntimeError):
                self.prepare()
        self.assert_unchanged()
        self.assertEqual((len(bpy.data.armatures), len(bpy.data.meshes)), counts)

    def test_root_metadata_failure_rolls_back_committed_data(self):
        original = gtasa_data.write

        def fail_root(datablock, values):
            if datablock == self.rig:
                original(datablock, values)
                raise RuntimeError("simulated asset metadata failure")
            return original(datablock, values)

        with mock.patch.object(gtasa_data, "write", side_effect=fail_root):
            with self.assertRaises(RuntimeError):
                self.prepare()
        self.assert_unchanged()

    def test_posed_skeleton_is_rejected(self):
        self.rig.pose.bones[0].rotation_mode = "XYZ"
        self.rig.pose.bones[0].rotation_euler.z = .2
        with self.assertRaises(ValueError):
            self.prepare()
        self.assert_unchanged()

    def test_object_shared_with_another_scene_is_rejected(self):
        other = bpy.data.scenes.new("shared imported ped")
        self.addCleanup(lambda: bpy.data.scenes.remove(other))
        other.collection.objects.link(self.parts[0])
        with self.assertRaises(ValueError):
            self.prepare()
        self.assert_unchanged()

    def test_bone_metadata_failure_restores_selection_and_staging(self):
        selected = set(bpy.context.selected_objects)
        counts = len(bpy.data.armatures), len(bpy.data.objects)
        original = gtasa_data.write

        def fail_bone(datablock, values):
            if isinstance(datablock, bpy.types.Bone):
                raise RuntimeError("simulated bone metadata failure")
            return original(datablock, values)

        with mock.patch.object(gtasa_data, "write", side_effect=fail_bone):
            with self.assertRaises(RuntimeError):
                self.prepare()
        self.assert_unchanged()
        self.assertEqual(set(bpy.context.selected_objects), selected)
        self.assertEqual((len(bpy.data.armatures), len(bpy.data.objects)), counts)
        self.assertEqual(bpy.context.mode, "OBJECT")


if __name__ == "__main__":
    suite = unittest.TestSuite(unittest.defaultTestLoader.loadTestsFromTestCase(test)
                               for test in (ExportTests, ImageMergeTests, ValidationTests,
                                            SceneReportTests, DragonFFPedTests))
    if not unittest.TextTestRunner(verbosity=2).run(suite).wasSuccessful():
        raise RuntimeError("Blender export tests failed")
