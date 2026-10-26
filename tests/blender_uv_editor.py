"""UV animation editing, slot identity and unchanged-field precision."""

import importlib
import json
import math
import struct
import subprocess
import tempfile
import sys
import unittest
import urllib.parse
from pathlib import Path

import bpy

sys.path.insert(0, str(Path(__file__).resolve().parent))
from blender_ped_parts import ADDON_MODULE

editor, data, templates, glb, faces = [importlib.import_module(ADDON_MODULE + "." + name)
    for name in ("uv_editor", "gtasa_data", "templates", "glb_file", "shared_faces")]


class UvEditorTests(unittest.TestCase):
    def test_unsafe_playback_and_float32_boundaries(self):
        def animation(times, **extra):
            return dict(name="own", keys=[dict(time=t, uv=list(editor.IDENTITY))
                                          for t in times], **extra)
        for entry in (animation([0]), animation([0, 0]), animation([0, 2, 1]),
                      animation([0, 0, 1]),
                      animation([0, 1], duration=0), animation([0, 1], duration=1e-40),
                      animation([0, 1e-40]), animation([0, 1], duration=1e-50)):
            with self.subTest(entry=entry):
                self.assertTrue(editor.playback_error(entry))
        self.assertFalse(editor.playback_error(animation([0, 1, 1])))
        self.assertFalse(editor.playback_error(animation([0, 0, 1, 1])))
        self.assertFalse(editor.playback_error(animation([0, 1], duration=2)))
        self.assertFalse(editor.playback_error(dict(name="placeholder")))

    def test_draft_remains_editable_but_cannot_export(self):
        editor.metadata(self.material, "ADD", entry={"name": "draft"})
        editor.key(self.material, 0, "ADD", entry={"time": 0., "uv": list(editor.IDENTITY)})
        self.assertEqual(len(editor.animations(self.material)[0]["keys"]), 1)
        data.write(bpy.context.object, {"role": "root", "drawDistance": 100.})
        bpy.context.window_manager.gtasa_category = "objects"
        with tempfile.TemporaryDirectory(prefix="rs_uv_draft_") as folder:
            target = Path(folder) / "objects/own_draft.glb"
            target.parent.mkdir()
            with self.assertRaises(RuntimeError):
                bpy.ops.export_scene.gtasa_glb(filepath=str(target), validate=False)
            self.assertFalse(target.exists())
        editor.key(self.material, 0, "ADD", entry={"time": 1., "uv": list(editor.IDENTITY)})
        self.assertFalse(editor.playback_error(editor.animations(self.material)[0]))

    def test_legacy_short_duration_can_be_repaired_without_changing_keys(self):
        keys = [{"time": t, "uv": list(editor.IDENTITY)} for t in (0., 1.)]
        data.write(self.material, {"uvAnimations": [{"name": "legacy", "duration": 1e-40,
                                                    "keys": keys}]})
        self.assertTrue(editor.playback_error(editor.animations(self.material)[0]))
        editor.metadata(self.material, "EDIT", index=0,
                        entry={"name": "legacy", "duration": 1.})
        self.assertEqual(editor.animations(self.material)[0]["keys"], keys)
        self.assertFalse(editor.playback_error(editor.animations(self.material)[0]))

    def setUp(self):
        previous = bpy.context.scene
        category = bpy.context.window_manager.gtasa_category
        before = templates.snapshot()
        self.addCleanup(templates.rollback, bpy.context, previous, category, before)
        bpy.context.window.scene = bpy.data.scenes.new("own UV scene")
        mesh = bpy.data.meshes.new("own UV mesh")
        mesh.from_pydata([(0, 0, 0), (1, 0, 0), (0, 1, 0)], [], [(0, 1, 2)])
        obj = bpy.data.objects.new("own UV mesh", mesh)
        bpy.context.scene.collection.objects.link(obj)
        bpy.context.view_layer.objects.active = obj
        self.material = bpy.data.materials.new("own UV material")
        mesh.materials.append(self.material)
        data.write(self.material, {"paint": "primary"})

    def test_metadata_edits_preserve_keys_and_other_material_data(self):
        editor.metadata(self.material, "ADD", entry={"name": "own"})
        editor.key(self.material, 0, "IDENTITY")
        keys = editor.animations(self.material)[0]["keys"]
        editor.metadata(self.material, "EDIT", index=0, entry={"name": "renamed", "duration": 2.})
        self.assertEqual(editor.animations(self.material)[0]["keys"], keys)
        self.assertEqual(data.get(self.material, ("paint",)), "primary")
        self.assertNotIn("slot", editor.animations(self.material)[0])

    def test_reordering_and_removal_preserve_effective_slots(self):
        editor.metadata(self.material, "ADD", entry={"name": "a"})
        editor.metadata(self.material, "ADD", entry={"name": "b"})
        editor.metadata(self.material, "UP", index=1)
        self.assertEqual(editor.animations(self.material), [{"name": "b", "slot": 1}, {"name": "a", "slot": 0}])
        editor.metadata(self.material, "REMOVE", index=0)
        self.assertEqual(editor.animations(self.material), [{"name": "a", "slot": 0}])

    def test_duplicate_slots_maximum_and_invalid_values_are_atomic(self):
        editor.metadata(self.material, "ADD", entry={"name": "a", "slot": 0})
        original = data.read(self.material)
        for entry in ({"name": "bad", "slot": 0}, {"name": "bad", "slot": 8},
                      {"name": "bad", "duration": -1}, {"name": "bad", "duration": math.inf},
                      {"name": "bad", "duration": True}, {"name": "x" * 32}, {"name": "é" * 20}):
            with self.subTest(entry=entry), self.assertRaises(ValueError):
                editor.metadata(self.material, "ADD", entry=entry)
            self.assertEqual(data.read(self.material), original)
        with self.assertRaisesRegex(ValueError, "32-bit floats"):
            editor.metadata(self.material, "ADD", entry={"name": "huge", "slot": 1, "duration": 1e40})
        self.assertEqual(data.read(self.material), original)
        for slot in range(1, 8):
            editor.metadata(self.material, "ADD", entry={"name": str(slot), "slot": slot})
        with self.assertRaises(ValueError):
            editor.metadata(self.material, "ADD", entry={"name": "ninth"})

    def test_equal_time_keys_preserve_order_and_insertion(self):
        editor.metadata(self.material, "ADD", entry={"name": "a"})
        a = {"time": 0., "uv": list(editor.IDENTITY)}
        b = {"time": 0., "uv": [1., 0., 0., 1., .5, 0.]}
        editor.key(self.material, 0, "ADD", entry=a)
        editor.key(self.material, 0, "ADD", entry=b)
        editor.key(self.material, 0, "ADD", index=1, entry=a)
        self.assertEqual(editor.animations(self.material)[0]["keys"], [a, a, b])

    def test_bad_key_shape_nonfinite_and_decreasing_times_do_not_mutate(self):
        editor.metadata(self.material, "ADD", entry={"name": "a"})
        editor.key(self.material, 0, "IDENTITY")
        original = data.read(self.material)
        for entry in ({"time": 2., "uv": [0.] * 5}, {"time": -1., "uv": list(editor.IDENTITY)},
                      {"time": 2., "uv": [math.nan] * 6}, {"time": 2., "uv": [1e40] * 6},
                      {"time": .5, "uv": list(editor.IDENTITY)}):
            with self.subTest(entry=entry), self.assertRaises(ValueError):
                editor.key(self.material, 0, "ADD", entry=entry)
            self.assertEqual(data.read(self.material), original)

    def test_clear_keys_restores_placeholder_and_last_removal_is_explicit(self):
        editor.metadata(self.material, "ADD", entry={"name": "a"})
        editor.key(self.material, 0, "ADD", entry={"time": 0., "uv": list(editor.IDENTITY)})
        with self.assertRaises(ValueError):
            editor.key(self.material, 0, "REMOVE", index=0)
        editor.key(self.material, 0, "CLEAR")
        self.assertEqual(editor.animations(self.material), [{"name": "a"}])

    def test_collision_material_is_rejected(self):
        data.write(self.material, {"surface": 0})
        with self.assertRaises(ValueError):
            editor.metadata(self.material, "ADD", entry={"name": "a"})
        self.assertEqual(data.read(self.material), {"surface": 0})

    def test_native_name_byte_limit_and_nul_are_atomic(self):
        original = data.read(self.material)
        for name in ('я' * 16, 'own\0suffix'):
            with self.assertRaisesRegex(ValueError, '31 UTF-8 bytes'):
                editor.metadata(self.material, 'ADD', entry={'name': name})
            self.assertEqual(data.read(self.material), original)
        editor.metadata(self.material, 'ADD', entry={'name': 'я' * 15 + 'a'})
        self.assertEqual(len(editor.animations(self.material)[0]['name'].encode('utf-8')), 31)

    def test_converter_catches_empty_owner_and_native_string_limits(self):
        data.write(bpy.context.object, {'role': 'root', 'drawDistance': 100.})
        data.write(self.material, {})
        bpy.context.window_manager.gtasa_category = 'objects'
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / 'objects/own_uv_checks.glb'
            path.parent.mkdir()
            self.assertEqual(bpy.ops.export_scene.gtasa_glb(filepath=str(path), validate=False), {'FINISHED'})
            document, binary = glb.read(str(path))
            cases = [([{'name': 'я' * 15 + 'a'}], 0, '0 error(s)'),
                     ([{'name': 'я' * 16}], 1, '31-byte native string'),
                     ([{'name': 'own\0suffix'}], 1, '31-byte native string'),
                     ([{'name': '', 'slot': 0}, {'name': 'later', 'slot': 0}], 1, 'share slot 0'),
                     ([{'name': 'first', 'slot': 0}, {'name': 'later', 'slot': 0}], 1, 'share slot 0')]
            converter = Path(__file__).resolve().parents[1] / 'build/ResourceConverter.exe'
            for values, expected_exit, message in cases:
                with self.subTest(values=values):
                    document['materials'][0]['extras'] = {'gtasa': {'uvAnimations': values}}
                    glb.write(str(path), document, binary)
                    result = subprocess.run([str(converter), 'validate', str(path)], capture_output=True, text=True)
                    self.assertEqual(result.returncode, expected_exit, result.stdout + result.stderr)
                    self.assertIn(message, result.stdout)

    def test_identity_values_follow_native_interpolator_semantics(self):
        editor.metadata(self.material, "ADD", entry={"name": "parameters"})
        editor.metadata(self.material, "ADD", entry={"name": "matrix", "interpolation": "linear"})
        editor.key(self.material, 0, "IDENTITY")
        editor.key(self.material, 1, "IDENTITY")
        values = editor.animations(self.material)
        # RW parameter identity: angle 0, scales 1/1, skew/offsets 0.
        self.assertEqual(values[0]["keys"][0]["uv"], [0., 1., 1., 0., 0., 0.])
        # RW linear identity: right (1,0), up (0,1), position (0,0).
        self.assertEqual(values[1]["keys"][0]["uv"], [1., 0., 0., 1., 0., 0.])

    def test_dialog_key_edit_retains_unchanged_original_components(self):
        rounded = lambda value: struct.unpack("f", struct.pack("f", value))[0]
        source = {"time": 1. / 7., "uv": [1. / 3., 0., 0., 1., 1. / 7., 0.]}
        baseline = {"time": rounded(source["time"]), "uv": list(map(rounded, source["uv"]))}
        editor.metadata(self.material, "ADD", entry={"name": "a"})
        editor.key(self.material, 0, "ADD", entry=source)
        edited = baseline["uv"][:]
        edited[5] = .5
        self.assertEqual(bpy.ops.gtasa.uv_key(action="EDIT", animation=0, index=0, time=baseline["time"], uv=edited,
            original=json.dumps(source), baseline=json.dumps(baseline)), {"FINISHED"})
        expected = {"time": source["time"], "uv": source["uv"][:5] + [.5]}
        self.assertEqual(editor.animations(self.material)[0]["keys"][0], expected)

    def test_dialog_metadata_retains_original_duration(self):
        original = {"name": "a", "duration": 1. / 3.}
        rounded = struct.unpack("f", struct.pack("f", original["duration"]))[0]
        editor.metadata(self.material, "ADD", entry=original)
        self.assertEqual(bpy.ops.gtasa.uv_animation(action="EDIT", index=0, animation_name="renamed",
            explicit_duration=True, duration=rounded, baseline=rounded, original=json.dumps(original)), {"FINISHED"})
        self.assertEqual(editor.animations(self.material), [{"name": "renamed", "duration": 1. / 3.}])

    def test_stale_dialog_and_foreign_material_cannot_write(self):
        editor.metadata(self.material, "ADD", entry={"name": "a"})
        original = data.read(self.material)
        with self.assertRaisesRegex(RuntimeError, "changed while editing"):
            bpy.ops.gtasa.uv_animation(action="EDIT", index=0, expected="[]")
        foreign = bpy.data.materials.new("foreign scene material")
        with self.assertRaisesRegex(RuntimeError, "no longer used"):
            bpy.ops.gtasa.uv_animation(action="ADD", target=foreign.name)
        self.assertEqual(data.read(self.material), original)

    def test_integer_spelled_negative_zero_survives_import_export(self):
        data.write(bpy.context.object, {"role": "root", "drawDistance": 100.})
        bpy.context.window_manager.gtasa_category = "objects"
        data.write(self.material, {"uvAnimations": [{"name": "signed", "keys": [
            {"time": 0., "uv": [-0.0, 1., 1., 0., 0., 0.]},
            {"time": 1., "uv": [0., 1., 1., 0., .5, 0.]}]}]})
        with tempfile.TemporaryDirectory(prefix="rs_signed_zero_") as folder:
            source = Path(folder) / "objects/own_signed.glb"
            source.parent.mkdir()
            self.assertEqual(bpy.ops.export_scene.gtasa_glb(filepath=str(source), validate=False), {"FINISHED"})
            raw = source.read_bytes()
            length = struct.unpack_from("<I", raw, 12)[0]
            chunk = raw[20:20 + length].rstrip(b" ").replace(b"-0.0", b"-0")
            chunk += b" " * (-len(chunk) % 4)
            tail = raw[20 + length:]
            source.write_bytes(struct.pack("<5I", glb.MAGIC, 2, 20 + len(chunk) + len(tail), len(chunk), glb.JSON_CHUNK) + chunk + tail)
            original = source.read_bytes()
            bpy.context.window.scene = bpy.data.scenes.new("signed imported")
            before = {material.as_pointer() for material in bpy.data.materials}
            self.assertEqual(bpy.ops.import_scene.gtasa_glb(filepath=str(source)), {"FINISHED"})
            imported = next(material for material in bpy.data.materials if material.as_pointer() not in before
                            and data.has(material, ("uvAnimations",)))
            value = data.get(imported, ("uvAnimations",))[0]["keys"][0]["uv"][0]
            self.assertEqual(math.copysign(1., value), -1.)
            exported = source.parent / "own_exported.glb"
            self.assertEqual(bpy.ops.export_scene.gtasa_glb(filepath=str(exported), validate=False), {"FINISHED"})
            document, _ = glb.read(str(exported))
            value = next(item["extras"]["gtasa"]["uvAnimations"][0]["keys"][0]["uv"][0]
                         for item in document["materials"] if "uvAnimations" in item.get("extras", {}).get("gtasa", {}))
            self.assertEqual(math.copysign(1., value), -1.)
            self.assertEqual(source.read_bytes(), original)

    def test_signed_zero_staging_keeps_relative_image_base(self):
        with tempfile.TemporaryDirectory(prefix="rs_signed_uri_") as folder:
            source, staged = Path(folder) / "source.glb", Path(folder) / "temp/staged.glb"
            staged.parent.mkdir()
            document = {"asset": {"version": "2.0"}, "materials": [{"extras": {"gtasa": {
                "uvAnimations": [{"name": "signed", "keys": [{"time": 0., "uv": [-0., 1., 1., 0., 0., 0.]}]}]}}}],
                "images": [{"uri": "textures/own.png"}]}
            glb.write(str(source), document, b"")
            original = source.read_bytes()
            self.assertEqual(faces.prepare_import(str(source), str(staged)), 0)
            copied, _ = glb.read(str(staged))
            self.assertTrue(copied["images"][0]["uri"].endswith("/textures/own.png"))
            self.assertEqual(urllib.parse.unquote(copied["images"][0]["uri"]),
                             (Path(folder) / "textures/own.png").as_posix())
            self.assertTrue(glb.has_negative_zero(copied))
            self.assertEqual(source.read_bytes(), original)


if __name__ == "__main__":
    result = unittest.TextTestRunner(verbosity=2).run(unittest.defaultTestLoader.loadTestsFromTestCase(UvEditorTests))
    if not result.wasSuccessful():
        raise RuntimeError("Blender UV editor tests failed")
