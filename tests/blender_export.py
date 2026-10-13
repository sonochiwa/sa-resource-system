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


dragonff_material = importlib.import_module(ADDON_MODULE + ".dragonff_material")


class DragonMaterialRnaFixture(bpy.types.PropertyGroup):
    ambient: bpy.props.FloatProperty(default=.5)
    diffuse: bpy.props.FloatProperty(default=.5)
    specular: bpy.props.FloatProperty(default=.5)


class DragonFFMaterialTests(unittest.TestCase):
    setUp = PedPartsTests.setUp

    def props(self, **values):
        return {"ambient": .75, "diffuse": .5, "specular": .25, **values}

    def material(self, **values):
        material = bpy.data.materials.new("DragonFF source material")
        material["dff"] = self.props(**values)
        self.parts[0].data.materials.append(material)
        return material

    def test_registered_operator_exports_surface_properties_and_validates(self):
        source = self.material(tex_name="base", tex_filters="6", tex_u_addr="2", tex_v_addr="3")
        for obj in bpy.context.selected_objects:
            obj.select_set(False)
        self.parts[0].select_set(True)
        self.assertEqual(bpy.ops.gtasa.convert_dragonff_materials(), {"FINISHED"})
        copied = self.parts[0].material_slots[0].material
        self.assertNotEqual(copied, source)
        values = gtasa_data.read(copied)
        self.assertEqual(values["surfaceProperties"], {"ambient": .75, "diffuse": .5, "specular": .25})
        self.assertEqual(values["textureHints"]["baseColor"], {"filterMode": 6, "addressU": 2, "addressV": 3})
        self.assertNotIn(gtasa_data.KEY, source)
        self.assertEqual(PedPartsTests.export(self), {"FINISHED"})
        result = io_ops.subprocess.run([str(Path(__file__).resolve().parents[1] / "build/ResourceConverter.exe"),
                                       "validate", str(self.path)], capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_environment_reflection_and_specular_mapping(self):
        props = self.props(export_env_map=True, env_map_tex="xshine", env_map_coef=.6,
                           env_map_fb_alpha=True, export_reflection=True, reflection_scale_x=2,
                           reflection_scale_y=3, reflection_offset_x=4, reflection_offset_y=5,
                           reflection_intensity=.8, export_specular=True, specular_texture="spec", specular_level=.4)
        result = dragonff_material.mapping(props)
        self.assertEqual(result["envMap"], {"mode": "wave", "texture": "xshine", "coefficient": .6,
                                           "framebufferAlpha": True, "scale": [2, 3],
                                           "transScale": [4, 5], "shininess": .8})
        self.assertEqual(result["specular"], {"texture": "spec", "factor": .4})
        self.assertNotIn("reflection", result)

    def test_reflection_without_environment_and_empty_specular(self):
        result = dragonff_material.mapping(self.props(export_reflection=True, export_specular=True, specular_level=0))
        self.assertIn("reflection", result)
        self.assertEqual(result["specular"], {"factor": 0})

    def test_camera_environment_without_texture(self):
        result = dragonff_material.mapping(self.props(export_env_map=True))
        self.assertEqual(result["envMap"], {"mode": "camera", "coefficient": 1, "framebufferAlpha": False})

    def test_dual_blend_values_and_bump_height_mapping(self):
        result = dragonff_material.mapping(self.props(export_dual_tex=True, dual_tex="second",
                                                      dual_src_blend="5", dual_dst_blend="6"))
        self.assertEqual(result["dualTexture"], {"texture": "second", "sourceBlend": 5, "destinationBlend": 6})
        result = dragonff_material.mapping(self.props(export_bump_map=True, bump_map_tex="bump",
                                                      bump_map_intensity=-.5, bump_dif_alpha=True, tex_name="base"))
        self.assertEqual(result["bumpMap"], {"texture": "bump", "bumpedTexture": "base", "coefficient": -.5})

    def test_conflicting_matfx_and_uv_animation_are_rejected(self):
        for values in ({"export_env_map": True, "export_dual_tex": True},
                       {"export_bump_map": True, "export_dual_tex": True},
                       {"export_animation": True}, {"force_dual_pass": True}):
            with self.subTest(values=values), self.assertRaises(ValueError):
                dragonff_material.mapping(self.props(**values))

    def test_invalid_numeric_settings_are_rejected(self):
        for values in ({"ambient": float("nan")}, {"ambient": 1e300}, {"diffuse": -1}, {"specular": True},
                       {"tex_name": "base", "tex_filters": "oops"},
                       {"export_dual_tex": True, "dual_src_blend": "12"},
                       {"export_env_map": "yes"}, {"export_reflection": True, "reflection_intensity": float("inf")}):
            with self.subTest(values=values), self.assertRaises(ValueError):
                dragonff_material.mapping(self.props(**values))

    def test_shared_material_and_mesh_peers_are_unchanged(self):
        material = self.material()
        old_mesh = self.parts[0].data
        self.parts[1].data = old_mesh
        dragonff_material.convert([self.parts[0]])
        self.assertEqual(self.parts[1].data, old_mesh)
        self.assertEqual(self.parts[1].material_slots[0].material, material)
        self.assertNotIn(gtasa_data.KEY, material)

    def test_two_selected_users_share_one_converted_material(self):
        material = self.material()
        self.parts[1].data.materials.append(material)
        self.assertEqual(dragonff_material.convert(self.parts), 1)
        self.assertEqual(self.parts[0].material_slots[0].material, self.parts[1].material_slots[0].material)

    def test_object_override_material_is_converted_without_changing_peer(self):
        material = self.material()
        self.parts[0].material_slots[0].link = "OBJECT"
        self.parts[0].material_slots[0].material = material
        old_mesh = self.parts[0].data
        self.parts[1].data = old_mesh
        dragonff_material.convert([self.parts[0]])
        self.assertNotEqual(self.parts[0].material_slots[0].material, material)
        self.assertEqual(self.parts[1].material_slots[0].material, material)

    def test_existing_gtasa_values_reject_whole_batch(self):
        material = self.material()
        gtasa_data.write(material, {"surfaceProperties": {"ambient": .1}})
        mesh = self.parts[0].data
        with self.assertRaises(ValueError):
            dragonff_material.convert(self.parts)
        self.assertEqual(self.parts[0].data, mesh)
        self.assertEqual(gtasa_data.get(material, ("surfaceProperties", "ambient")), .1)

    def test_material_write_failure_discards_all_staged_data(self):
        material = self.material()
        mesh = self.parts[0].data
        counts = len(bpy.data.materials), len(bpy.data.meshes)
        with mock.patch.object(gtasa_data, "write", side_effect=RuntimeError("simulated material failure")):
            with self.assertRaises(RuntimeError):
                dragonff_material.convert(self.parts)
        self.assertEqual(self.parts[0].data, mesh)
        self.assertEqual(self.parts[0].material_slots[0].material, material)
        self.assertEqual((len(bpy.data.materials), len(bpy.data.meshes)), counts)

    def test_assignment_failure_restores_data_and_object_overrides(self):
        material = self.material()
        self.parts[1].data.materials.append(material)
        for obj in self.parts:
            obj.material_slots[0].link = "OBJECT"
            obj.material_slots[0].material = material
        originals = [obj.data for obj in self.parts]
        counts = len(bpy.data.materials), len(bpy.data.meshes)
        assign = dragonff_material.assign

        def fail_second(obj, *args):
            assign(obj, *args)
            if obj == self.parts[1]:
                raise RuntimeError("simulated post-assignment failure")

        with mock.patch.object(dragonff_material, "assign", side_effect=fail_second):
            with self.assertRaises(RuntimeError):
                dragonff_material.convert(self.parts)
        self.assertEqual([obj.data for obj in self.parts], originals)
        self.assertTrue(all(obj.material_slots[0].material == material for obj in self.parts))
        self.assertEqual((len(bpy.data.materials), len(bpy.data.meshes)), counts)

    def register_rna(self):
        self.assertFalse(hasattr(bpy.types.Material, "dff"))
        bpy.utils.register_class(DragonMaterialRnaFixture)
        bpy.types.Material.dff = bpy.props.PointerProperty(type=DragonMaterialRnaFixture)

        def cleanup():
            del bpy.types.Material.dff
            bpy.utils.unregister_class(DragonMaterialRnaFixture)

        self.addCleanup(cleanup)

    def test_registered_rna_fields_are_read_without_custom_property_dict(self):
        self.register_rna()
        material = bpy.data.materials.new("RNA imported material")
        material.dff.ambient = .75
        material.dff.diffuse = .5
        material.dff.specular = 0
        self.assertIsNone(material.get("dff"))
        self.parts[0].data.materials.append(material)
        dragonff_material.convert([self.parts[0]])
        copied = self.parts[0].material_slots[0].material
        self.assertEqual(gtasa_data.get(copied, ("surfaceProperties",)), {"ambient": .75, "diffuse": .5, "specular": 0})

    def test_registered_but_unset_rna_defaults_are_not_imported(self):
        self.register_rna()
        material = bpy.data.materials.new("ordinary material with defaults")
        self.assertIsNone(dragonff_material.imported(material))


image_scope = importlib.import_module(ADDON_MODULE + ".image_scope")


class ImageScopeTests(unittest.TestCase):
    setUp = PedPartsTests.setUp

    def document(self):
        return {"images": [{"name": name, "bufferView": i, "mimeType": "image/png"}
                           for i, name in enumerate(("foreign", "owned", "owned.dds", "declared"))],
                "textures": [{"source": 0}, {"source": 1, "extensions": {"MSFT_texture_dds": {"source": 2}}}],
                "materials": [{"pbrMetallicRoughness": {"baseColorTexture": {"index": 1}}}],
                "bufferViews": [{"buffer": 0, "byteOffset": i*4, "byteLength": 4} for i in range(4)],
                "buffers": [{"byteLength": 16}]}

    def test_connected_texture_and_dds_are_reindexed_and_kept(self):
        d = self.document()
        binary, removed = image_scope.retain(d, b"FOREOWN!DDS!DECL", set())
        self.assertEqual(removed, 2)
        self.assertEqual([i["name"] for i in d["images"]], ["owned", "owned.dds"])
        self.assertEqual(d["materials"][0]["pbrMetallicRoughness"]["baseColorTexture"]["index"], 0)
        self.assertEqual(d["textures"][0]["extensions"]["MSFT_texture_dds"]["source"], 1)
        self.assertEqual(binary, b"OWN!DDS!")

    def test_declared_unused_texture_is_kept(self):
        d = self.document()
        d["nodes"] = [{"extras": {"gtasa": {"role": "root", "textures": {"declared": {}}}}}]
        _, removed = image_scope.retain(d, b"FOREOWN!DDS!DECL", set())
        self.assertEqual(removed, 1)
        self.assertIn("declared", [i["name"] for i in d["images"]])

    def test_named_matfx_and_uri_reference_images_are_kept(self):
        d = self.document()
        d["materials"][0]["extras"] = {"gtasa": {"envMap": {"texture": "declared", "mode": "camera"}}}
        image_scope.retain(d, b"FOREOWN!DDS!DECL", set())
        self.assertIn("declared", [i["name"] for i in d["images"]])
        d = self.document()
        d["images"][3]["uri"] = "../textures/declared.png"
        d["materials"][0]["extras"] = {"gtasa": {"specular": {"factor": 1, "texture": "../textures/declared.png"}}}
        image_scope.retain(d, b"FOREOWN!DDS!DECL", set())
        self.assertIn("declared", [i["name"] for i in d["images"]])

    def test_declared_name_ending_in_png_is_a_name(self):
        d = self.document()
        d["images"][3]["name"] = "declared.png"
        d["nodes"] = [{"extras": {"gtasa": {"role": "root", "textures": {"declared.png": {}}}}}]
        image_scope.retain(d, b"FOREOWN!DDS!DECL", set())
        self.assertIn("declared.png", [i["name"] for i in d["images"]])

    def test_foreign_same_name_does_not_displace_connected_image(self):
        d = self.document()
        d["images"][0]["name"] = "owned"
        image_scope.retain(d, b"FOREOWN!DDS!DECL", {"owned"})
        self.assertEqual(len([i for i in d["images"] if i["name"] == "owned"]), 1)
        self.assertEqual(d["images"][0]["bufferView"], 0)

    def test_view_shared_with_retained_image_and_accessor_is_not_removed(self):
        d = self.document()
        d["images"][0]["bufferView"] = 1
        d["accessors"] = [{"bufferView": 3, "componentType": 5126, "count": 1, "type": "SCALAR"}]
        binary, _ = image_scope.retain(d, b"FOREOWN!DDS!DECL", set())
        self.assertEqual(glb_file.view_bytes(d, binary, d["images"][0]["bufferView"]), b"OWN!")
        self.assertEqual(glb_file.view_bytes(d, binary, d["accessors"][0]["bufferView"]), b"DECL")

    def test_extension_texture_indices_are_remapped(self):
        d = self.document()
        d["materials"] = [{"extensions": {"KHR_materials_specular": {"specularTexture": {"index": 1}}}}]
        image_scope.retain(d, b"FOREOWN!DDS!DECL", set())
        self.assertEqual(d["materials"][0]["extensions"]["KHR_materials_specular"]["specularTexture"]["index"], 0)

    def test_real_export_excludes_foreign_scene_image(self):
        owned = bpy.data.images.new("scope owned", width=2, height=2)
        foreign = bpy.data.images.new("scope foreign image beyond thirty one characters", width=2, height=2)
        self.addCleanup(lambda: bpy.data.images.remove(owned))
        self.addCleanup(lambda: bpy.data.images.remove(foreign))
        for image, obj in ((owned, self.parts[0]),):
            material = bpy.data.materials.new("scope owned material")
            material.use_nodes = True
            node = material.node_tree.nodes.new("ShaderNodeTexImage")
            node.image = image
            material.node_tree.links.new(node.outputs["Color"], material.node_tree.nodes.get("Principled BSDF").inputs["Base Color"])
            obj.data.materials.append(material)
        material = bpy.data.materials.new("scope foreign material")
        material.use_nodes = True
        material.node_tree.nodes.new("ShaderNodeTexImage").image = foreign
        self.assertEqual(PedPartsTests.export(self), {"FINISHED"})
        document, _ = glb_file.read(str(self.path))
        self.assertEqual([i["name"] for i in document.get("images", [])], [owned.name])

    def test_report_counts_exclude_removed_reference_images(self):
        d = self.document()
        for index, uri in ((0, "foreign.png"), (1, "owned.png")):
            d["images"][index].pop("bufferView")
            d["images"][index]["uri"] = uri
        glb_file.write(str(self.path), d, b"FOREOWN!DDS!DECL")
        result = image_scope.trim(str(self.path), self.scene, (("foreign", "owned"), 1, ("foreign", "owned")))
        self.assertEqual(result, (("owned",), 1, ("owned",)))

    def test_filter_failure_preserves_existing_destination(self):
        self.path.write_bytes(b"previous export")
        with mock.patch.object(image_scope, "trim", side_effect=RuntimeError("simulated image filter failure")):
            try:
                result = PedPartsTests.export(self)
            except RuntimeError:
                result = {"CANCELLED"}
        self.assertEqual(result, {"CANCELLED"})
        self.assertEqual(self.path.read_bytes(), b"previous export")
        self.assertEqual(list(self.path.parent.glob(".gtasa_export_*")), [])


reference_texture = importlib.import_module(ADDON_MODULE + ".reference_texture")
asset_users = importlib.import_module(ADDON_MODULE + ".asset_users")


class ReferenceTextureTests(unittest.TestCase):
    def setUp(self):
        self.directory = tempfile.TemporaryDirectory()
        self.addCleanup(self.directory.cleanup)
        self.folder = Path(self.directory.name)
        self.path = self.folder / "reference.glb"
        generated = bpy.data.images.new("reference fixture", width=2, height=2, alpha=True)
        generated.pixels[:] = [.25, .5, .75, 1] * 4
        generated.filepath_raw = str(self.folder / "owned.png")
        generated.file_format = "PNG"
        generated.save()
        bpy.data.images.remove(generated)
        self.png = (self.folder / "owned.png").read_bytes()
        self.source = bpy.data.images.load(str(self.folder / "owned.png"), check_existing=False)
        self.source.name = "fixture.txd/owned/0"
        self.addCleanup(lambda: bpy.data.images.remove(self.source))
        self.dds = b"DDS " + bytes(28) + b"PNGH" + hashlib.sha256(self.png).digest() + bytes(60)
        self.write_reference()

    def write_reference(self, dds=None):
        dds = self.dds if dds is None else dds
        document = {"images": [{"name": "owned", "mimeType": "image/png", "bufferView": 0},
                               {"name": "owned.dds", "mimeType": glb_file.DDS_MIME, "bufferView": 1}],
                    "textures": [{"source": 0, "sampler": 0,
                                  "extensions": {glb_file.DDS_EXTENSION: {"source": 1}}}],
                    "materials": [{"pbrMetallicRoughness": {"baseColorTexture": {"index": 0}}}],
                    "samplers": [{"magFilter": 9728, "minFilter": 9984}],
                    "bufferViews": [{"buffer": 0, "byteOffset": 0, "byteLength": len(self.png)},
                                    {"buffer": 0, "byteOffset": len(self.png), "byteLength": len(dds)}],
                    "buffers": [{"byteLength": len(self.png) + len(dds)}]}
        glb_file.write(str(self.path), document, self.png + dds)

    def test_unchanged_rgba_stages_packed_png_dds_and_sampler(self):
        result = reference_texture.prepare([self.source], self.path)
        copied = result[self.source]
        self.addCleanup(lambda: bpy.data.images.remove(copied))
        self.assertIsNot(copied, self.source)
        self.assertIsNotNone(copied.packed_file)
        self.assertEqual(bytes(copied.packed_file.data), self.png)
        self.assertEqual(bytes(copied[glb_file.DDS]), self.dds)
        self.assertEqual(list(copied[glb_file.SAMPLER]), [9728, 9984, 10497, 10497])
        self.assertNotIn(glb_file.DDS, self.source)

    def test_alpha_edit_is_rejected_without_leaking_images(self):
        values = list(self.source.pixels)
        values[3] = .5
        self.source.pixels[:] = values
        before = set(bpy.data.images)
        with self.assertRaisesRegex(ValueError, "including alpha"):
            reference_texture.prepare([self.source], self.path)
        self.assertEqual(set(bpy.data.images), before)

    def test_unmatched_image_rolls_back_previously_staged_image(self):
        unmatched = bpy.data.images.new("missing", width=2, height=2)
        self.addCleanup(lambda: bpy.data.images.remove(unmatched))
        before = set(bpy.data.images)
        with self.assertRaisesRegex(ValueError, "no matching"):
            reference_texture.prepare([self.source, unmatched], self.path)
        self.assertEqual(set(bpy.data.images), before)

    def test_stale_dds_hash_is_rejected(self):
        self.write_reference(self.dds[:36] + bytes(32) + self.dds[68:])
        with self.assertRaisesRegex(ValueError, "DDS does not match"):
            reference_texture.prepare([self.source], self.path)

    def test_color_space_change_is_rejected(self):
        self.source.colorspace_settings.name = "Non-Color"
        with self.assertRaisesRegex(ValueError, "color space"):
            reference_texture.prepare([self.source], self.path)

    def test_reference_raster_settings_replace_mipmap_request(self):
        objects, material = self.mesh_users()
        node = next(node for node in material.node_tree.nodes if node.type == "TEX_IMAGE")
        shader = material.node_tree.nodes.get("Principled BSDF")
        material.node_tree.links.new(node.outputs["Color"], shader.inputs["Base Color"])
        gtasa_data.write(material, {"textureHints": {"baseColor": {"mipmaps": True, "filterMode": 6}}})
        entries = reference_texture.catalog(self.path)
        entries["owned"][5].update({"compression": "bc1", "mipmaps": False, "rasterFormat": "DXT1"})
        values = reference_texture.material_hints(material, entries)
        self.assertEqual(values["textureHints"]["baseColor"],
                         {"compression": "bc1", "mipmaps": False, "rasterFormat": "DXT1", "filterMode": 6})
        self.assertTrue(gtasa_data.get(material, ("textureHints", "baseColor", "mipmaps")))

    def test_local_shared_png_is_read_but_network_uri_is_rejected(self):
        document = {"images": [{"name": "owned", "uri": "owned.png"}]}
        glb_file.write(str(self.path), document, b"")
        self.assertEqual(reference_texture.catalog(self.path)["owned"][1], self.png)
        document["images"][0]["uri"] = "https://example.com/owned.png"
        glb_file.write(str(self.path), document, b"")
        with self.assertRaisesRegex(ValueError, "local relative"):
            reference_texture.catalog(self.path)

    def mesh_users(self):
        mesh = bpy.data.meshes.new("reference shared mesh")
        mesh.from_pydata([(0, 0, 0), (1, 0, 0), (0, 1, 0)], [], [(0, 1, 2)])
        material = bpy.data.materials.new("reference shared material")
        material.use_nodes = True
        material.node_tree.nodes.new("ShaderNodeTexImage").image = self.source
        mesh.materials.append(material)
        objects = [bpy.data.objects.new("reference user " + str(i), mesh) for i in range(2)]
        for obj in objects:
            bpy.context.scene.collection.objects.link(obj)

        def cleanup():
            for obj in objects:
                bpy.data.objects.remove(obj, do_unlink=True)
            for data in tuple(bpy.data.meshes):
                if data.name.startswith("reference shared mesh"):
                    bpy.data.meshes.remove(data)
            for data in tuple(bpy.data.materials):
                if data.name.startswith("reference shared material"):
                    bpy.data.materials.remove(data)

        self.addCleanup(cleanup)
        return objects, material

    def test_selected_user_copies_shared_mesh_material_and_group(self):
        objects, material = self.mesh_users()
        group = bpy.data.node_groups.new("reference shared group", "ShaderNodeTree")
        self.addCleanup(lambda: bpy.data.node_groups.remove(group))
        group.nodes.new("ShaderNodeTexImage").image = self.source
        material.node_tree.nodes.new("ShaderNodeGroup").node_tree = group
        old = objects[0].data
        self.assertEqual(reference_texture.reuse(objects[:1], self.path), 1)
        self.assertIs(objects[1].data, old)
        self.assertIsNot(objects[0].data, old)
        copied = objects[0].material_slots[0].material
        staged = next(iter(asset_users.images(copied)))
        self.addCleanup(lambda: bpy.data.images.remove(staged))
        copied_group = next(node.node_tree for node in copied.node_tree.nodes if node.type == "GROUP")
        self.addCleanup(lambda: bpy.data.node_groups.remove(copied_group))
        self.assertIsNot(copied_group, group)
        self.assertEqual(asset_users.images(material), {self.source})
        self.assertEqual(asset_users.images(copied), {staged})

    def test_post_assignment_failure_restores_whole_batch(self):
        objects, material = self.mesh_users()
        originals = [obj.data for obj in objects]
        counts = tuple(len(data) for data in (bpy.data.images, bpy.data.meshes, bpy.data.materials))
        original_assign = reference_texture.assign

        def fail(obj, *args):
            original_assign(obj, *args)
            if obj == objects[-1]:
                raise RuntimeError("simulated reference assignment failure")

        with mock.patch.object(reference_texture, "assign", side_effect=fail):
            with self.assertRaisesRegex(RuntimeError, "assignment failure"):
                reference_texture.reuse(objects, self.path)
        self.assertEqual([obj.data for obj in objects], originals)
        self.assertEqual(tuple(len(data) for data in (bpy.data.images, bpy.data.meshes, bpy.data.materials)), counts)


if __name__ == "__main__":
    suite = unittest.TestSuite(unittest.defaultTestLoader.loadTestsFromTestCase(test)
                               for test in (ExportTests, ImageMergeTests, ValidationTests,
                                            SceneReportTests, DragonFFPedTests, DragonFFMaterialTests,
                                            ImageScopeTests, ReferenceTextureTests))
    if not unittest.TextTestRunner(verbosity=2).run(suite).wasSuccessful():
        raise RuntimeError("Blender export tests failed")
