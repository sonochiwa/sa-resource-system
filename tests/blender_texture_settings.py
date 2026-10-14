"""Typed dictionary texture settings, ownership and export preservation."""

import importlib
import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

import bpy

sys.path.insert(0, str(Path(__file__).resolve().parent))
from blender_ped_parts import ADDON_MODULE, ROOT

editor, data, templates, glb, dictionary = [importlib.import_module(ADDON_MODULE + "." + name)
    for name in ("texture_settings", "gtasa_data", "templates", "glb_file", "dictionary_images")]


class TextureSettingsTests(unittest.TestCase):
    def setUp(self):
        previous = bpy.context.scene
        category = bpy.context.window_manager.gtasa_category
        before = templates.snapshot()
        self.addCleanup(templates.rollback, bpy.context, previous, category, before)
        bpy.context.window.scene = bpy.data.scenes.new("own dictionary scene")
        mesh = bpy.data.meshes.new("own mesh")
        mesh.from_pydata([(0, 0, 0), (.2, 0, 0), (0, .2, 0)], [], [(0, 1, 2)])
        self.root = bpy.data.objects.new("own_weapon", mesh)
        bpy.context.scene.collection.objects.link(self.root)
        data.write(self.root, {"role": "root", "drawDistance": 100., "basedOn": "weapons/colt45"})
        bpy.context.window_manager.gtasa_category = "weapons"
        self.folder = tempfile.TemporaryDirectory(prefix="rs_dictionary_")
        self.addCleanup(self.folder.cleanup)

    def image(self):
        image = bpy.data.images.new("artist dictionary image", width=2, height=2)
        image.pixels = [1., 0., 0., 1.] * 4
        image.filepath_raw = str(Path(self.folder.name) / "artist.png")
        image.file_format = "PNG"
        image.save()
        image = bpy.data.images.load(image.filepath_raw, check_existing=False)
        image.pack()
        return image

    def test_add_edit_remove_preserve_siblings_and_unset_fields(self):
        editor.change(self.root, "ADD", "own_weaponicon", {"filter": 255, "wrapU": 15, "mipmaps": False})
        editor.change(self.root, "ADD", "other", {})
        editor.change(self.root, "EDIT", "own_weaponicon", {"compression": "bc2"})
        self.assertEqual(data.get(self.root, ("textures", "own_weaponicon")), {"compression": "bc2"})
        self.assertEqual(data.get(self.root, ("basedOn",)), "weapons/colt45")
        editor.change(self.root, "REMOVE", "other")
        self.assertEqual(data.get(self.root, ("textures",)), {"own_weaponicon": {"compression": "bc2"}})

    def test_invalid_types_and_ranges_fail_without_mutation(self):
        original = data.read(self.root)
        for settings in ({"filter": 256}, {"filter": True}, {"filter": "bad"},
                         {"wrapU": 16}, {"mipmaps": 1}, {"compression": "bad"},
                         {"rasterFormat": ""}, {"unknown": 1}):
            with self.subTest(settings=settings), self.assertRaises(ValueError):
                editor.change(self.root, "ADD", "own_weaponicon", settings)
            self.assertEqual(data.read(self.root), original)

    def test_duplicate_and_invalid_names_do_not_overwrite(self):
        editor.change(self.root, "ADD", "Icon", {})
        original = data.read(self.root)
        for name in ("icon", "", "x" * 32, "bad\nname", "шляпа"):
            with self.subTest(name=name), self.assertRaises(ValueError):
                editor.change(self.root, "ADD", name, {})
            self.assertEqual(data.read(self.root), original)

    def test_binding_and_removal_update_ownership(self):
        image = self.image()
        editor.change(self.root, "ADD", "own_weaponicon", {}, image)
        self.assertTrue(image.use_fake_user)
        self.assertEqual(self.root[dictionary.CACHE]["own_weaponicon"], image[dictionary.UID])
        with self.assertRaisesRegex(ValueError, "another dictionary name"):
            editor.change(self.root, "ADD", "alias", {}, image)
        editor.change(self.root, "REMOVE", "own_weaponicon")
        self.assertNotIn(dictionary.CACHE, self.root)
        self.assertIn(image.name, bpy.data.images)

    def test_unpacked_binding_is_rejected_without_root_changes(self):
        image = bpy.data.images.new("unpacked", width=2, height=2)
        original = data.read(self.root)
        with self.assertRaisesRegex(ValueError, "Pack"):
            editor.change(self.root, "ADD", "own_weaponicon", {}, image)
        self.assertEqual(data.read(self.root), original)
        self.assertNotIn(dictionary.UID, image)

    def test_binding_failure_restores_root_and_image_properties(self):
        image = self.image()
        original = data.read(self.root)
        fake = image.use_fake_user
        original_note = dictionary.note
        def fail(*args):
            original_note(*args)
            raise RuntimeError("forced ownership failure")
        with mock.patch.object(dictionary, "note", side_effect=fail), self.assertRaisesRegex(RuntimeError, "forced"):
            editor.change(self.root, "ADD", "own_weaponicon", {}, image)
        self.assertEqual(data.read(self.root), original)
        self.assertNotIn(dictionary.CACHE, self.root)
        self.assertNotIn(dictionary.UID, image)
        self.assertEqual(image.use_fake_user, fake)

    def test_operator_preserves_numeric_modes_and_optional_false(self):
        self.assertEqual(bpy.ops.gtasa.dictionary_texture(action="ADD", texture_name="own_weaponicon",
            filter_set=True, filter=editor.RAW, filter_raw=255, wrapU_set=True, wrapU=editor.RAW, wrapU_raw=15,
            mipmaps_set=True, mipmaps=False), {"FINISHED"})
        self.assertEqual(data.get(self.root, ("textures", "own_weaponicon")), {"filter": 255, "wrapU": 15, "mipmaps": False})
        with self.assertRaisesRegex(RuntimeError, "changed while editing"):
            bpy.ops.gtasa.dictionary_texture(action="EDIT", texture_name="own_weaponicon", expected="{}")

    def test_export_keeps_owned_image_and_original_metadata(self):
        image = self.image()
        # Original reference metadata must survive the temporary UUID filename.
        digest = glb.hashlib.sha256(bytes(image.packed_file.data)).hexdigest()
        image[glb.SHA256] = digest
        # The DDS tag needs to match the PNG before restore attaches it.
        payload = bytearray(b"DDS " + b"\0" * 124)
        payload[glb.DDS_TAG_OFFSET:glb.DDS_TAG_OFFSET + 4] = glb.DDS_TAG
        payload[glb.DDS_TAG_OFFSET + 4:glb.DDS_TAG_OFFSET + 36] = bytes.fromhex(digest)
        image[glb.DDS] = bytes(payload)
        editor.change(self.root, "ADD", "own_weaponicon", {"compression": "bc2", "mipmaps": False}, image)
        image.name = "friendly renamed image"
        original_path = image.filepath_raw
        path = Path(self.folder.name) / "weapons/own_weapon.glb"
        path.parent.mkdir(parents=True)
        self.assertEqual(bpy.ops.export_scene.gtasa_glb(filepath=str(path), validate=False), {"FINISHED"})
        document, _ = glb.read(str(path))
        self.assertEqual(document["images"][0]["name"], "own_weaponicon")
        self.assertTrue(glb.dds_links(document))
        self.assertEqual(image.filepath_raw, original_path)
        self.assertNotIn("_rs_", json.dumps(document))

    def test_copied_image_identity_cannot_export_an_arbitrary_image(self):
        image = self.image()
        editor.change(self.root, "ADD", "own_weaponicon", {}, image)
        copied = image.copy()
        copied.pixels = [0., 1., 0., 1.] * 4
        self.assertEqual(copied[dictionary.UID], image[dictionary.UID])
        original = data.read(self.root)
        with self.assertRaisesRegex(ValueError, "ambiguous"):
            editor.change(self.root, "EDIT", "own_weaponicon", {}, copied)
        self.assertEqual(data.read(self.root), original)
        path = Path(self.folder.name) / "weapons/own_weapon.glb"
        path.parent.mkdir(parents=True)
        path.write_bytes(b"original destination")
        original_path = image.filepath_raw
        with self.assertRaisesRegex(RuntimeError, "ambiguous"):
            bpy.ops.export_scene.gtasa_glb(filepath=str(path), validate=False)
        self.assertEqual(path.read_bytes(), b"original destination")
        self.assertEqual(image.filepath_raw, original_path)
        replacement = self.image()
        editor.change(self.root, "EDIT", "own_weaponicon", {}, replacement)
        self.assertEqual(bpy.ops.export_scene.gtasa_glb(filepath=str(path), validate=False), {"FINISHED"})
        self.assertEqual(glb.read(str(path))[0]["images"][0]["name"], "own_weaponicon")


if __name__ == "__main__":
    result = unittest.TextTestRunner(verbosity=2).run(unittest.defaultTestLoader.loadTestsFromTestCase(TextureSettingsTests))
    if not result.wasSuccessful():
        raise RuntimeError("Blender dictionary texture settings tests failed")
