"""Check that the game preview cannot become saved or exported geometry."""

import importlib
import shutil
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

import bpy

sys.path.insert(0, str(Path(__file__).resolve().parent))
from blender_ped_parts import ADDON_MODULE, glb_file, gtasa_data

addon = importlib.import_module(ADDON_MODULE)
view = importlib.import_module(ADDON_MODULE + ".game_view")
io_ops = importlib.import_module(ADDON_MODULE + ".io_ops")
storage = importlib.import_module(ADDON_MODULE + ".game_view_storage")


class GameViewTests(unittest.TestCase):
    def setUp(self):
        view.restore(bpy.context)
        bpy.ops.wm.read_homefile(use_empty=True)
        self.temporary = tempfile.TemporaryDirectory()
        self.path = Path(self.temporary.name) / "vehicles" / "own_car.glb"
        self.path.parent.mkdir()
        bpy.context.window_manager.gtasa_category = "vehicles"
        self.root = self.object("own_car", {"role": "root", "vehicleType": "automobile",
                                           "colors": [[0, 0]]})
        self.wheels = []
        for side, position in (("rf", (1, 1, 0)), ("lf", (-1, 1, 0)),
                               ("rr", (1, -1, 0)), ("lr", (-1, -1, 0))):
            pivot = self.object(side, {"role": "wheel", "side": side}, self.root)
            pivot.location = position
            self.wheels.append(pivot)
        self.mesh = self.object("own_wheel", {}, self.wheels[0], mesh=True)
        self.material = bpy.data.materials.new("own_paint")
        self.material.diffuse_color = (.2, .3, .4, 1)
        gtasa_data.write(self.material, {"paint": "primary"})
        self.mesh.data.materials.append(self.material)
        self.damaged = self.object("damaged", {"state": "damaged"}, self.root, mesh=True)
        self.hidden = self.object("already_hidden", {}, self.root, mesh=True)
        self.hidden.hide_set(True)
        bpy.context.view_layer.update()
        self.palette = mock.patch.object(view, "palette", return_value=[(255, 0, 0)])
        self.palette.start()
        self.colour = tuple(self.material.diffuse_color)

    def tearDown(self):
        view.restore(bpy.context)
        self.palette.stop()
        self.temporary.cleanup()

    def object(self, name, metadata, parent=None, mesh=False):
        geometry = None
        if mesh:
            geometry = bpy.data.meshes.new(name)
            geometry.from_pydata([(0, 0, 0), (0, 1, 0), (0, 0, 1)], [], [(0, 1, 2)])
        obj = bpy.data.objects.new(name, geometry)
        bpy.context.scene.collection.objects.link(obj)
        obj.parent = parent
        gtasa_data.write(obj, metadata)
        return obj

    def show(self):
        bpy.context.window_manager.gtasa_game_view = True
        self.assertEqual(len(view.copies()), 3)
        self.assertTrue(self.damaged.hide_get())
        self.assertNotEqual(tuple(self.material.diffuse_color), self.colour)

    def assert_restored(self):
        self.assertFalse(view.state())
        self.assertFalse(any("(game view)" in obj.name for obj in bpy.data.objects))
        self.assertFalse(self.damaged.hide_get())
        self.assertTrue(self.hidden.hide_get())
        self.assertEqual(tuple(self.material.diffuse_color), self.colour)

    def export(self):
        return bpy.ops.export_scene.gtasa_glb(filepath=str(self.path),
                                               check_first=False, validate=False)

    def test_preview_export_matches_unshown_asset(self):
        self.assertEqual(self.export(), {"FINISHED"})
        baseline = glb_file.read(str(self.path))
        self.show()
        self.assertEqual(self.export(), {"FINISHED"})
        self.assertEqual(glb_file.read(str(self.path)), baseline)
        self.assertEqual(len(view.copies()), 3)
        bpy.context.window_manager.gtasa_game_view = False
        self.assert_restored()

    def test_failed_export_keeps_destination_and_preview(self):
        self.path.write_bytes(b"previous file")
        self.show()
        with mock.patch.object(io_ops, "write_export", side_effect=ValueError("blocked")):
            try:
                result = self.export()
            except RuntimeError:
                result = {"CANCELLED"}
        self.assertEqual(result, {"CANCELLED"})
        self.assertEqual(self.path.read_bytes(), b"previous file")
        self.assertEqual(len(view.copies()), 3)

    def test_save_excludes_copies_and_tint_then_restores_view(self):
        self.show()
        path = self.path.parent / "own_car.blend"
        bpy.ops.wm.save_as_mainfile(filepath=str(path))
        self.assertEqual(len(view.copies()), 3)
        copied = str(path) + ".copy.blend"
        shutil.copyfile(path, copied)
        with bpy.data.libraries.load(copied) as (source, target):
            self.assertNotIn(view.COPIES, source.collections)
            self.assertFalse(any("(game view)" in name for name in source.objects))
            target.materials = ["own_paint"]
        self.assertEqual(tuple(target.materials[0].diffuse_color), self.colour)

    def test_load_clears_preview_state_before_next_scene(self):
        self.show()
        bpy.ops.wm.read_homefile(use_empty=True)
        self.assertFalse(view.state())

    def test_reopened_save_has_original_geometry_colour_and_visibility(self):
        self.show()
        path = self.path.parent / "reopen.blend"
        bpy.ops.wm.save_as_mainfile(filepath=str(path))
        bpy.ops.wm.open_mainfile(filepath=str(path))
        self.assertFalse(view.state())
        self.assertNotIn(view.COPIES, bpy.data.collections)
        self.assertFalse(any("(game view)" in obj.name for obj in bpy.data.objects))
        self.assertFalse(bpy.data.objects["damaged"].hide_get())
        self.assertTrue(bpy.data.objects["already_hidden"].hide_get())
        self.assertEqual(tuple(bpy.data.materials["own_paint"].diffuse_color), self.colour)

    def test_failed_save_restores_view_and_original_hidden_state(self):
        self.show()
        storage._save_pre(None)
        self.assert_restored()
        storage._save_post(None)
        self.assertEqual(len(view.copies()), 3)
        self.assertTrue(self.damaged.hide_get())
        bpy.context.window_manager.gtasa_game_view = False
        self.assert_restored()

    def test_save_from_other_scene_restores_original_preview(self):
        self.show()
        original = bpy.context.scene
        other = bpy.data.scenes.new("other scene")
        bpy.context.window.scene = other
        path = self.path.parent / "other_scene.blend"
        bpy.ops.wm.save_as_mainfile(filepath=str(path))
        self.assertEqual(view.state()["scene"], original.name)
        self.assertEqual(len(view.copies()), 3)
        self.assertEqual(bpy.context.scene, other)

    def test_disable_restores_original_visibility_and_material(self):
        self.show()
        addon.unregister()
        try:
            self.assertFalse(any("(game view)" in obj.name for obj in bpy.data.objects))
            self.assertFalse(self.damaged.hide_get())
            self.assertTrue(self.hidden.hide_get())
            self.assertEqual(tuple(self.material.diffuse_color), self.colour)
        finally:
            addon.register()


class GamePaletteTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.game = Path(self.temporary.name)
        self.prefs = bpy.context.preferences.addons[ADDON_MODULE].preferences
        self.previous = self.prefs.game_directory
        self.prefs.game_directory = str(self.game)
        self.addCleanup(setattr, self.prefs, "game_directory", self.previous)
        legacy = self.game / "data/carcols.dat"
        legacy.parent.mkdir()
        legacy.write_text("col\n255, 0, 0\nend\n", encoding="ascii")

    def test_preview_reads_converted_palette_even_with_conflicting_legacy_file(self):
        converted = self.game / "content/data/carcols.dat"
        converted.parent.mkdir(parents=True)
        converted.write_text("col\n0, 255, 0\nend\n", encoding="ascii")
        self.assertEqual(Path(view.palette_path(bpy.context)), converted)
        self.assertEqual(view.palette(bpy.context), [(0, 255, 0)])

    def test_legacy_palette_alone_is_not_used(self):
        self.assertIsNone(view.palette_path(bpy.context))
        self.assertIsNone(view.palette(bpy.context))


if __name__ == "__main__":
    unittest.main(argv=[sys.argv[0]])
