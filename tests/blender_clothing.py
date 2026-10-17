"""Headless Blender regression tests; generated meshes, no game files."""

import subprocess
import importlib
import shutil
import sys
import tempfile
import unittest
from pathlib import Path

import bpy

sys.path.insert(0, str(Path(__file__).resolve().parent))
from blender_ped_parts import ROOT, ADDON_MODULE, make_part, make_rig, checker, gtasa_data, glb_file
clothing_view = importlib.import_module(ADDON_MODULE + ".clothing_view")


class ClothingTests(unittest.TestCase):
    def setUp(self):
        clothing_view.restore(bpy.context)
        for key in ("texture", "fat_texture", "muscle_texture"):
            setattr(bpy.context.window_manager, "gtasa_clothing_" + key, "")
        if bpy.context.object and bpy.context.object.mode != "OBJECT":
            bpy.ops.object.mode_set(mode="OBJECT")
        for obj in list(bpy.data.objects):
            bpy.data.objects.remove(obj, do_unlink=True)
        for collection in list(bpy.data.collections):
            bpy.data.collections.remove(collection)
        self.scene = bpy.context.scene
        self.rig = make_rig(self.scene)
        gtasa_data.write(self.rig, {"role": "root"})
        self.parts = []
        for shape in ("normal", "fat", "ripped"):
            obj = make_part(self.scene, self.rig, shape)
            obj.data.uv_layers.new(name="UVMap")
            gtasa_data.write(obj, {"bodyShape": shape})
            attr = obj.data.attributes.new("_VERTEX_ID", "FLOAT", "POINT")
            for index, value in enumerate(attr.data):
                value.value = index
            self.parts.append(obj)
        bpy.context.window_manager.gtasa_category = "clothes/models"
        folder = tempfile.TemporaryDirectory(prefix="rs_blender_clothing_")
        self.addCleanup(folder.cleanup)
        self.path = Path(folder.name) / "clothes" / "models" / "test.glb"
        self.path.parent.mkdir(parents=True)
        self.addCleanup(lambda: clothing_view.restore(bpy.context))

    def export(self):
        return bpy.ops.export_scene.gtasa_glb(filepath=str(self.path), validate=False)

    def validate(self):
        self.assertEqual(self.export(), {"FINISHED"})
        result = subprocess.run([str(ROOT / "build" / "ResourceConverter.exe"),
                                 "validate", str(self.path)], capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def reject(self, message):
        self.assertTrue(any(level == "ERROR" and message in text for level, _, text
                            in checker.check_scene(self.scene)))
        self.path.write_bytes(b"preserve existing GLB")
        try:
            result = self.export()
        except RuntimeError:
            result = {"CANCELLED"}
        self.assertEqual(result, {"CANCELLED"})
        self.assertEqual(self.path.read_bytes(), b"preserve existing GLB")

    def test_valid_hidden_shapes_exclude_other_scene(self):
        self.parts[1].hide_set(True)
        other = bpy.data.scenes.new("foreign clothing")
        foreign = make_part(other, self.rig, "foreign")
        gtasa_data.write(foreign, {"bodyShape": "fat"})
        self.validate()
        self.assertTrue(self.parts[1].hide_get())

    def test_missing_shape(self):
        gtasa_data.write(self.parts[1], {})
        self.reject("bodyShape fat")

    def test_missing_uv_stops_export_and_preserves_destination(self):
        self.parts[1].data.uv_layers.remove(self.parts[1].data.uv_layers[0])
        self.reject("clothing needs a UV map")

    def test_disabled_normals_stop_export_and_preserve_destination(self):
        gtasa_data.write(self.parts[1].data, {"normals": False})
        self.reject("clothing normals must be enabled")

    def test_foreign_scene_material_does_not_block_export(self):
        other = bpy.data.scenes.new("unfinished foreign clothing")
        foreign = make_part(other, self.rig, "foreign")
        material = bpy.data.materials.new("foreign invalid paint")
        gtasa_data.write(material, {"paint": "invalid"})
        foreign.data.materials.append(material)
        self.validate()
        document, _ = glb_file.read(str(self.path))
        self.assertNotIn(material.name, [entry.get("name") for entry in document.get("materials", [])])

    def test_duplicate_shape(self):
        gtasa_data.write(self.parts[1], {"bodyShape": "normal"})
        self.reject("bodyShape normal")

    def test_bad_id_type(self):
        mesh = self.parts[1].data
        mesh.attributes.remove(mesh.attributes["_VERTEX_ID"])
        mesh.attributes.new("_VERTEX_ID", "INT", "POINT")
        self.reject("Float attribute on Point")

    def test_fractional_id(self):
        self.parts[1].data.attributes["_VERTEX_ID"].data[1].value = .5
        self.reject("whole numbers")

    def test_negative_id(self):
        self.parts[1].data.attributes["_VERTEX_ID"].data[0].value = -1
        self.reject("whole numbers")

    def test_out_of_range_id(self):
        self.parts[1].data.attributes["_VERTEX_ID"].data[0].value = 65535
        self.reject("whole numbers")

    def test_missing_id(self):
        self.parts[1].data.attributes["_VERTEX_ID"].data[1].value = 3
        self.reject("every ID")

    def test_changed_winding(self):
        mesh = self.parts[1].data
        mesh.polygons[0].flip()
        self.reject("winding")

    def test_different_skeleton(self):
        self.parts[1].modifiers[0].object = make_rig(self.scene)
        self.reject("same skeleton")

    def test_skeleton_outside_export_scene(self):
        other = bpy.data.scenes.new("skeleton storage")
        other.collection.objects.link(self.rig)
        for collection in list(self.rig.users_collection):
            if collection != other.collection:
                collection.objects.unlink(self.rig)
        root = bpy.data.objects.new("clothing root", None)
        self.scene.collection.objects.link(root)
        gtasa_data.write(root, {"role": "root"})
        self.reject("skeleton in this scene")

    def test_unweighted_vertex(self):
        self.parts[1].vertex_groups[0].remove([1])
        self.reject("no positive weight")

    def test_nonfinite_coordinates_preserve_existing_export(self):
        self.parts[1].data.vertices[0].co.x = float("nan")
        self.reject("vertex 0 has non-finite coordinates")

    def test_nan_weight_preserves_existing_export(self):
        self.parts[1].vertex_groups.new(name="bone_5").add([0], float("nan"), "REPLACE")
        self.reject("negative or non-finite bone weights")

    def test_duplicate_bone_id(self):
        gtasa_data.write(self.rig.data.bones["bone_1"], {"boneId": 0})
        self.reject("unique non-negative")

    def test_disconnected_skeleton(self):
        bpy.context.view_layer.objects.active = self.rig
        bpy.ops.object.mode_set(mode="EDIT")
        self.rig.data.edit_bones["bone_1"].parent = None
        bpy.ops.object.mode_set(mode="OBJECT")
        self.reject("one root bone")

    def test_missing_armature(self):
        self.parts[1].modifiers[0].object = None
        self.reject("exactly one Armature")

    def test_import_untextured_materials_preserves_unused_material(self):
        material = bpy.data.materials.new("clothing material")
        for obj in self.parts:
            obj.data.materials.append(material)
        self.validate()
        document, binary = glb_file.read(str(self.path))
        document.pop("images", None)
        document["materials"].append({"name": "unused clothing material"})
        glb_file.write(str(self.path), document, binary)
        original = self.path.read_bytes()
        for obj in list(bpy.data.objects):
            bpy.data.objects.remove(obj, do_unlink=True)
        self.assertEqual(bpy.ops.import_scene.gtasa_glb(filepath=str(self.path)), {"FINISHED"})
        self.assertIsNotNone(bpy.data.materials.get("unused clothing material"))
        self.assertEqual(self.path.read_bytes(), original)
        self.assertFalse(any(level == "ERROR" for level, _, _ in checker.check_scene(self.scene)))

    def test_missing_ids_warn_but_allow_valid_export(self):
        for obj in self.parts:
            obj.data.attributes.remove(obj.data.attributes["_VERTEX_ID"])
        self.assertTrue(any(level == "WARNING" and "no _VERTEX_ID" in message
                            for level, _, message in checker.check_scene(self.scene)))
        self.validate()

    def test_preview_game_ratios(self):
        self.assertEqual(clothing_view.ratios(0, 0), (1, 0, 0))
        self.assertEqual(clothing_view.ratios(200, 0), (1, 0, 0))
        self.assertEqual(clothing_view.ratios(600, 250), (.25, .5, .25))
        self.assertEqual(clothing_view.ratios(1000, 1000), (0, .5, .5))

    def test_preview_shapes_restore_visibility(self):
        self.parts[1].hide_set(True)
        for shape in ("normal", "fat", "ripped"):
            clothing_view.apply(bpy.context, shape)
            self.assertTrue(all(obj.hide_get() for obj in self.parts))
            copy = bpy.data.objects[next(iter(clothing_view.copies()))]
            self.assertEqual(gtasa_data.get(copy, ("bodyShape",)), shape)
        clothing_view.restore(bpy.context)
        self.assertEqual([obj.hide_get() for obj in self.parts], [False, True, False])

    def test_preview_blends_by_vertex_id_and_preserves_sources(self):
        for obj, offset in zip(self.parts, (0, 2, 4)):
            for vertex in obj.data.vertices:
                vertex.co.x += offset
        fat = self.parts[1].data
        coordinates = [v.co.copy() for v in fat.vertices]
        for vertex, item, index in zip(fat.vertices, fat.attributes["_VERTEX_ID"].data, (2, 0, 1)):
            vertex.co = coordinates[index]
            item.value = index
        original = [[tuple(v.co) for v in obj.data.vertices] for obj in self.parts]
        wm = bpy.context.window_manager
        wm.gtasa_clothing_fat, wm.gtasa_clothing_muscle = 600, 250
        clothing_view.apply(bpy.context, "BLEND")
        copy = bpy.data.objects[next(iter(clothing_view.copies()))]
        self.assertAlmostEqual(copy.data.vertices[0].co.x, 2)
        self.assertAlmostEqual(copy.data.vertices[0].co.y, 0)
        self.assertFalse(any(level == "ERROR" for level, _, _ in checker.check_scene(self.scene)))
        wm.gtasa_clothing_fat, wm.gtasa_clothing_muscle = 1000, 1000
        copy = bpy.data.objects[next(iter(clothing_view.copies()))]
        self.assertAlmostEqual(copy.data.vertices[0].co.x, 3)
        self.assertEqual(original, [[tuple(v.co) for v in obj.data.vertices] for obj in self.parts])

    def test_preview_export_keeps_three_original_shapes(self):
        clothing_view.apply(bpy.context, "BLEND")
        self.validate()
        document, _ = glb_file.read(str(self.path))
        meshes = [node for node in document["nodes"] if "mesh" in node]
        self.assertEqual(len(meshes), 3)
        self.assertEqual(clothing_view.state()["mode"], "BLEND")
        self.assertTrue(all(obj.hide_get() for obj in self.parts))

    def test_preview_failed_export_restores_view(self):
        clothing_view.apply(bpy.context, "fat")
        self.parts[1].modifiers[0].object = None
        self.reject("exactly one Armature")
        self.assertFalse(clothing_view.state())
        self.assertEqual([obj.hide_get() for obj in self.parts], [False, False, False])

    def test_preview_repeated_blend_does_not_leak_meshes(self):
        count = len(bpy.data.meshes)
        for _ in range(3):
            clothing_view.apply(bpy.context, "BLEND")
            self.assertEqual(len(bpy.data.meshes), count + 1)
        clothing_view.restore(bpy.context)
        self.assertEqual(len(bpy.data.meshes), count)

    def test_preview_save_excludes_copy_and_restores_view(self):
        clothing_view.apply(bpy.context, "BLEND")
        path = str(self.path.parent / "clothing.blend")
        bpy.ops.wm.save_as_mainfile(filepath=path)
        self.assertEqual(clothing_view.state()["mode"], "BLEND")
        copy_path = path + ".copy.blend"
        shutil.copyfile(path, copy_path)
        with bpy.data.libraries.load(copy_path) as (source, _):
            self.assertEqual(len([name for name in source.objects if name.startswith("normal")]), 1)
            self.assertNotIn("GTA SA clothing preview", source.collections)

    def test_preview_unregister_restores_sources(self):
        resource_system = importlib.import_module(ADDON_MODULE)
        count = len(bpy.data.meshes)
        clothing_view.apply(bpy.context, "BLEND")
        resource_system.unregister()
        try:
            self.assertEqual(len(bpy.data.meshes), count)
            self.assertEqual([obj.hide_get() for obj in self.parts], [False, False, False])
        finally:
            resource_system.register()

    def test_preview_failed_save_restores_view(self):
        clothing_view.apply(bpy.context, "BLEND")
        clothing_view._save_pre(None)
        self.assertFalse(clothing_view.copies())
        clothing_view._save_post(None)
        self.assertEqual(clothing_view.state()["mode"], "BLEND")
        self.assertEqual(len(clothing_view.copies()), 1)

    def test_preview_load_handler_restores_sources(self):
        clothing_view.apply(bpy.context, "BLEND")
        clothing_view._load_pre(None)
        self.assertFalse(clothing_view.state())
        self.assertEqual([obj.hide_get() for obj in self.parts], [False, False, False])

    def texture(self, shape, colour, size=2):
        folder = self.path.parent / shape
        folder.mkdir()
        image = bpy.data.images.new("fixture", width=size, height=size, alpha=True)
        image.pixels[:] = list(colour) * (size * size)
        image.filepath_raw = str(folder / (shape + ".png"))
        image.file_format = "PNG"
        image.save()
        bpy.data.images.remove(image)
        return str(folder)

    def test_preview_texture_blends_rgb_and_keeps_normal_alpha(self):
        wm = bpy.context.window_manager
        wm.gtasa_clothing_texture = self.texture("normal", (1, 0, 0, 1))
        wm.gtasa_clothing_fat_texture = self.texture("fat", (0, 1, 0, .5))
        wm.gtasa_clothing_muscle_texture = self.texture("ripped", (0, 0, 1, .25))
        wm.gtasa_clothing_fat, wm.gtasa_clothing_muscle = 600, 250
        images, materials = len(bpy.data.images), len(bpy.data.materials)
        clothing_view.apply(bpy.context, "BLEND")
        record = clothing_view.state()
        image = bpy.data.images[record["images"][-1]]
        for actual, expected in zip(image.pixels[:4], (63/255, 127/255, 63/255, 1)):
            self.assertAlmostEqual(actual, expected, places=5)
        self.assertTrue(all(len(obj.data.materials) == 0 for obj in self.parts))
        self.validate()
        document, _ = glb_file.read(str(self.path))
        self.assertFalse(document.get("images"))
        clothing_view.restore(bpy.context)
        self.assertEqual(len(bpy.data.images), images)
        self.assertEqual(len(bpy.data.materials), materials)

    def test_preview_texture_dimension_error_cleans_up(self):
        wm = bpy.context.window_manager
        wm.gtasa_clothing_texture = self.texture("normal", (1, 1, 1, 1))
        wm.gtasa_clothing_fat_texture = self.texture("fat", (1, 1, 1, 1), 4)
        images, materials, meshes = len(bpy.data.images), len(bpy.data.materials), len(bpy.data.meshes)
        with self.assertRaisesRegex(ValueError, "matching dimensions"):
            clothing_view.apply(bpy.context, "BLEND")
        self.assertFalse(clothing_view.state())
        self.assertEqual((len(bpy.data.images), len(bpy.data.materials), len(bpy.data.meshes)),
                         (images, materials, meshes))

    def test_preview_invalid_texture_cleans_up(self):
        folder = self.path.parent / "invalid"
        folder.mkdir()
        (folder / "bad.png").write_bytes(b"not a PNG")
        bpy.context.window_manager.gtasa_clothing_texture = str(folder)
        count = len(bpy.data.meshes)
        with self.assertRaisesRegex(ValueError, "cannot load clothing preview PNG"):
            clothing_view.apply(bpy.context, "BLEND")
        self.assertFalse(clothing_view.state())
        self.assertEqual(len(bpy.data.meshes), count)

    def test_preview_rename_restores_visibility_and_removes_copy(self):
        clothing_view.apply(bpy.context, "BLEND")
        self.parts[1].name = "renamed source"
        copy = bpy.data.objects[next(iter(clothing_view.copies()))]
        copy.name = "renamed preview"
        self.assertIn(copy.name, clothing_view.copies())
        clothing_view.restore(bpy.context)
        self.assertNotIn("renamed preview", bpy.data.objects)
        self.assertFalse(self.parts[1].hide_get())

    def test_preview_switch_scene_restores_original_scene(self):
        clothing_view.apply(bpy.context, "BLEND")
        other = bpy.data.scenes.new("preview switch")
        old = bpy.context.window.scene
        bpy.context.window.scene = other
        try:
            self.assertEqual(clothing_view.suspend(bpy.context), "OFF")
        finally:
            bpy.context.window.scene = old
        self.assertTrue(all(not obj.hide_get() for obj in self.parts))
        self.assertFalse(clothing_view.copies())

    def test_preview_blends_uvs(self):
        for obj, coordinate in zip(self.parts, (0, 1, .5)):
            uv = obj.data.uv_layers.active or obj.data.uv_layers.new(name="UVMap")
            for item in uv.data:
                item.uv = (coordinate, coordinate)
        wm = bpy.context.window_manager
        wm.gtasa_clothing_fat, wm.gtasa_clothing_muscle = 600, 250
        clothing_view.apply(bpy.context, "BLEND")
        copy = bpy.data.objects[next(iter(clothing_view.copies()))]
        self.assertAlmostEqual(copy.data.uv_layers[0].data[0].uv.x, .625)


if __name__ == "__main__":
    suite = unittest.defaultTestLoader.loadTestsFromTestCase(ClothingTests)
    if not unittest.TextTestRunner(verbosity=2).run(suite).wasSuccessful():
        raise RuntimeError("Blender clothing tests failed")
