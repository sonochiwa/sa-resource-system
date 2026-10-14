"""Own weapon/upgrade geometry preparation and dictionary image ownership."""

import importlib
import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

import bpy
from mathutils import Vector

sys.path.insert(0, str(Path(__file__).resolve().parent))
from blender_ped_parts import ADDON_MODULE, ROOT

prepare, data, templates, glb, dictionary = [importlib.import_module(ADDON_MODULE + "." + module)
    for module in ("asset_prepare", "gtasa_data", "templates", "glb_file", "dictionary_images")]


class AssetPrepareTests(unittest.TestCase):
    def setUp(self):
        self.previous = bpy.context.scene
        self.category = bpy.context.window_manager.gtasa_category
        self.before = templates.snapshot()
        self.addCleanup(templates.rollback, bpy.context, self.previous, self.category, self.before)
        self.scene = bpy.data.scenes.new("own source geometry")
        bpy.context.window.scene = self.scene
        mesh = bpy.data.meshes.new("own_mesh")
        mesh.from_pydata([(0, 0, 0), (1, 0, 0), (0, 1, 0)], [], [(0, 1, 2)])
        self.source = bpy.data.objects.new("own_mesh", mesh)
        self.scene.collection.objects.link(self.source)
        self.source.location = (2, 3, 4)
        self.source.scale.x = -1
        self.scene.cursor.location = (1, 2, 3)
        bpy.context.view_layer.update()
        folder = tempfile.TemporaryDirectory(prefix="rs_asset_prepare_")
        self.addCleanup(folder.cleanup)
        self.folder = Path(folder.name)

    def export(self, category, name):
        path = self.folder / category / (name + ".glb")
        path.parent.mkdir(parents=True, exist_ok=True)
        self.assertEqual(bpy.ops.export_scene.gtasa_glb(filepath=str(path), validate=False), {"FINISHED"})
        return path, glb.read(str(path))[0]

    def icon(self):
        image = bpy.data.images.new("artist PNG", width=2, height=2)
        image.pixels = [1., 0., 0., 1.] * 4
        path = self.folder / "artist-icon.png"
        image.filepath_raw = str(path)
        image.file_format = "PNG"
        image.save()
        return path

    def test_weapon_geometry_origin_and_source_are_preserved(self):
        original = self.source.data
        world = [self.source.matrix_world @ vertex.co for vertex in original.vertices]
        origin = self.scene.cursor.location.copy()
        prepare.prepare(bpy.context, [self.source], "own_weapon", "weapons")
        copies = [obj for obj in bpy.context.scene.objects if obj.type == "MESH"]
        self.assertEqual(len(copies), 1)
        self.assertEqual(self.source.data, original)
        self.assertNotEqual(copies[0].data, original)
        for vertex, expected in zip(copies[0].data.vertices, world):
            self.assertLess((vertex.co - (expected - origin)).length, 1e-6)
        root = data.root_object()
        self.assertEqual(data.get(root, ("drawDistance",)), 100.)
        self.assertNotIn("legacyId", data.read(root))
        path, _ = self.export("weapons", "own_weapon")
        result = subprocess.run([str(ROOT / "build/ResourceConverter.exe"), "validate", str(path)],
                                capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_owned_icon_wins_name_collision_and_private_records_do_not_export(self):
        path = self.icon()
        foreign = bpy.data.images.new("own_weaponicon", width=2, height=2)
        foreign.pixels = [0., 1., 0., 1.] * 4
        prepare.prepare(bpy.context, [self.source], "own_weapon", "weapons", icon=str(path))
        root = data.root_object()
        self.assertIn(dictionary.CACHE, root)
        image = next(i for i in bpy.data.images if dictionary.UID in i)
        image.name = "friendly icon name"
        original_path = image.filepath_raw
        image.pixels = [0., 0., 1., 1.] * 4
        exported, document = self.export("weapons", "own_weapon")
        self.assertEqual(image.filepath_raw, original_path)
        self.assertEqual([i["name"] for i in document["images"]], ["own_weaponicon"])
        _, binary = glb.read(str(exported))
        png = self.folder / "exported-icon.png"
        png.write_bytes(glb.view_bytes(document, binary, document["images"][0]["bufferView"]))
        decoded = bpy.data.images.load(str(png), check_existing=False)
        self.assertLess(abs(decoded.pixels[2] - 1.), 1e-6)
        self.assertLess(abs(decoded.pixels[0]), 1e-6)
        text = json.dumps(document)
        self.assertNotIn(dictionary.CACHE, text)
        self.assertNotIn(dictionary.UID, text)
        self.assertNotIn(dictionary.OWNED, text)
        self.assertIn(dictionary.CACHE, root)

    def test_invalid_icon_rolls_back_scene_data_and_context(self):
        before = templates.snapshot()
        with self.assertRaisesRegex(ValueError, "PNG"):
            prepare.prepare(bpy.context, [self.source], "own_weapon", "weapons",
                            icon=str(self.folder / "missing.png"))
        self.assertEqual(templates.snapshot(), before)
        self.assertEqual(bpy.context.scene, self.scene)

    def test_second_geometry_failure_rolls_back_partial_preparation(self):
        second = self.source.copy()
        self.scene.collection.objects.link(second)
        before = templates.snapshot()
        original = prepare.copy_geometry
        calls = []
        def fail(*args):
            obj = original(*args)
            calls.append(obj)
            if len(calls) == 2:
                raise RuntimeError("forced geometry failure")
            return obj
        with mock.patch.object(prepare, "copy_geometry", side_effect=fail):
            with self.assertRaisesRegex(RuntimeError, "forced"):
                prepare.prepare(bpy.context, [self.source, second], "own_weapon", "weapons")
        self.assertEqual(templates.snapshot(), before)
        self.assertEqual(bpy.context.scene, self.scene)

    def test_upgrade_wheel_shop_data_and_inherited_damage(self):
        parent = bpy.data.objects.new("source damaged version", None)
        self.scene.collection.objects.link(parent)
        data.write(parent, {"state": "damaged"})
        self.source.parent = parent
        values = {"slot": "wheel", "wheelSets": [{"set": 3}],
                  "shop": {"price": 1234, "garages": ["transfender"], "name": "Own wheel"}}
        prepare.prepare(bpy.context, [self.source], "own_wheel", "vehicles/upgrades", values)
        root = data.read(data.root_object())
        self.assertEqual(root["wheelSets"], [{"set": 3}])
        self.assertEqual(root["shop"]["price"], 1234)
        self.assertEqual(root["flags"], ["damageable"])
        copy = next(obj for obj in bpy.context.scene.objects if obj.type == "MESH")
        self.assertEqual(data.get(copy, ("state",)), "damaged")

    def test_invalid_upgrade_slot_and_fitment_do_not_mutate_scene(self):
        before = templates.snapshot()
        for values in ({"slot": "bad"}, {"slot": "spoiler", "wheelSets": [{"set": 0}]},
                       {"slot": "spoiler", "vehicles": ["../escape"]}, {"slot": "wheel"}):
            with self.subTest(values=values), self.assertRaises(ValueError):
                prepare.prepare(bpy.context, [self.source], "own_part", "vehicles/upgrades", values)
        self.assertEqual(templates.snapshot(), before)

    def test_invalid_nested_upgrade_settings_are_rejected_before_creation(self):
        before = templates.snapshot()
        for values in ({"slot": "wheel", "wheelSets": [{"set": 4}]},
                       {"slot": "wheel", "wheelSets": [{"set": True}]},
                       {"slot": "spoiler", "vehicles": "vehicles/infernus"},
                       {"slot": "spoiler", "shop": {"price": -1}},
                       {"slot": "spoiler", "shop": {"price": 100, "name": ""}},
                       {"slot": "spoiler", "linkedUpgrade": "objects/other"}):
            with self.subTest(values=values), self.assertRaises(ValueError):
                prepare.prepare(bpy.context, [self.source], "own_part", "vehicles/upgrades", values)
        self.assertEqual(templates.snapshot(), before)

    def test_export_failure_restores_icon_path_and_destination(self):
        prepare.prepare(bpy.context, [self.source], "own_weapon", "weapons", icon=str(self.icon()))
        image = next(i for i in bpy.data.images if dictionary.UID in i)
        original_path = image.filepath_raw
        path = self.folder / "weapons" / "own_weapon.glb"
        path.parent.mkdir()
        path.write_bytes(b"original destination")
        with mock.patch.object(dictionary, "mark", side_effect=ValueError("forced icon failure")):
            with self.assertRaisesRegex(RuntimeError, "forced icon failure"):
                bpy.ops.export_scene.gtasa_glb(filepath=str(path), validate=False)
        self.assertEqual(image.filepath_raw, original_path)
        self.assertEqual(path.read_bytes(), b"original destination")

    def test_upgrade_operator_sets_slot_fitment_and_price(self):
        self.source.select_set(True)
        bpy.context.view_layer.objects.active = self.source
        self.assertEqual(bpy.ops.gtasa.prepare_upgrade(model_name="own_spoiler", slot="spoiler",
            vehicles="vehicles/infernus\nvehicles/infernus", sold=True, price=1200,
            garage="transfender", display_name="Own spoiler"), {"FINISHED"})
        root = data.read(data.root_object())
        self.assertEqual(root["vehicles"], ["vehicles/infernus"])
        self.assertEqual(root["shop"]["price"], 1200)


if __name__ == "__main__":
    result = unittest.TextTestRunner(verbosity=2).run(
        unittest.defaultTestLoader.loadTestsFromTestCase(AssetPrepareTests))
    if not result.wasSuccessful():
        raise RuntimeError("Blender asset preparation tests failed")
