"""Resource creation workflows using generated references, without game files."""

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
from blender_ped_parts import ADDON_MODULE, ROOT, make_rig, make_part

templates, gtasa_data, glb_file, checker = (
    importlib.import_module(ADDON_MODULE + "." + name)
    for name in ("templates", "gtasa_data", "glb_file", "checker"))


class TemplateTests(unittest.TestCase):
    def setUp(self):
        self.scene = bpy.context.scene
        bpy.context.window_manager.gtasa_category = "NONE"
        self.before = templates.snapshot()
        self.folder = tempfile.TemporaryDirectory(prefix="rs_templates_")
        self.addCleanup(self.folder.cleanup)
        self.addCleanup(templates.rollback, bpy.context, self.scene, "NONE", self.before)

    def path(self, category, name="reference"):
        path = Path(self.folder.name) / category / (name + ".glb")
        path.parent.mkdir(parents=True, exist_ok=True)
        return path

    def export(self, path):
        self.assertEqual(bpy.ops.export_scene.gtasa_glb(
            filepath=str(path), validate=False), {"FINISHED"})
        return glb_file.read(str(path))[0]

    def test_new_object_isolated_export_and_collision_validate(self):
        original = set(self.scene.objects)
        self.assertEqual(bpy.ops.gtasa.new_object(model_name="own_box"), {"FINISHED"})
        self.assertNotEqual(bpy.context.scene, self.scene)
        self.assertEqual(set(self.scene.objects), original)
        self.assertFalse(any(level == "ERROR" for level, _, _ in
                             checker.check_scene(bpy.context.scene)))
        path = self.path("objects", "own_box")
        doc = self.export(path)
        roots = [n for n in doc["nodes"] if n.get("extras", {}).get("gtasa", {}).get("role") == "root"]
        self.assertEqual(len(roots), 1)
        self.assertEqual(roots[0]["name"], "own_box")
        self.assertNotIn("legacyId", roots[0]["extras"]["gtasa"])
        self.assertEqual(len(doc["meshes"]), 1)
        self.assertTrue(any(n.get("extras", {}).get("gtasa", {}).get("collision", {}).get("shape") == "box"
                            for n in doc["nodes"]))
        result = subprocess.run([str(ROOT / "build" / "ResourceConverter.exe"),
                                 "validate", str(path)], capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def make_ped_reference(self):
        scene = bpy.data.scenes.new("generated reference")
        bpy.context.window.scene = scene
        rig = make_rig(scene)
        make_part(scene, rig, "reference_body")
        gtasa_data.put(rig, ("legacyId",), 7)
        bpy.context.window_manager.gtasa_category = "peds"
        path = self.path("peds")
        self.export(path)
        bpy.context.window.scene = self.scene
        bpy.context.window_manager.gtasa_category = "NONE"
        return path, scene, rig

    def test_object_images_are_scoped_and_declared_dictionary_is_retained(self):
        foreign = bpy.data.images.new("foreign image beyond thirty one characters", width=2, height=2)
        material = bpy.data.materials.new("foreign invalid material")
        material.use_nodes = True
        material.node_tree.nodes.new("ShaderNodeTexImage").image = foreign
        gtasa_data.write(material, {"paint": "invalid"})
        obj = make_part(self.scene, None, "foreign object")
        obj.data.materials.append(material)
        templates.create(bpy.context, "own_box")
        root = gtasa_data.root_object()
        gtasa_data.put(root, ("textures",), {"own_icon": {"mipmaps": False}})
        bpy.data.images.new("own_icon", width=2, height=2)
        owned = bpy.data.images.new("own_texture", width=2, height=2)
        body = next(o for o in bpy.context.scene.objects if o.type == "MESH")
        tree = body.active_material.node_tree
        node = tree.nodes.new("ShaderNodeTexImage")
        node.image = owned
        tree.links.new(node.outputs["Color"], tree.nodes.get("Principled BSDF").inputs["Base Color"])
        findings = checker.check_scene(bpy.context.scene)
        self.assertFalse(any(subject in (material.name, foreign.name) for _, subject, _ in findings))
        document = self.export(self.path("objects", "own_box"))
        self.assertEqual({image["name"] for image in document["images"]}, {"own_icon", "own_texture"})

    def test_new_ped_reference_keeps_skin_and_source(self):
        path, source, rig = self.make_ped_reference()
        source_data = json.dumps(gtasa_data.read(rig), sort_keys=True)
        source_mesh = next(obj.data for obj in source.objects if obj.type == "MESH")
        original_file = path.read_bytes()
        self.assertEqual(bpy.ops.gtasa.reference_template(
            filepath=str(path), model_name="own_ped"), {"FINISHED"})
        root = gtasa_data.root_object()
        self.assertEqual(root.name, "own_ped")
        self.assertNotIn("legacyId", gtasa_data.read(root))
        self.assertEqual(json.dumps(gtasa_data.read(rig), sort_keys=True), source_data)
        self.assertEqual(path.read_bytes(), original_file)
        self.assertTrue(all(obj.data != source_mesh for obj in bpy.context.scene.objects if obj.type == "MESH"))
        doc = self.export(self.path("peds", "own_ped"))
        self.assertEqual(len(doc["skins"]), 1)
        self.assertEqual(len(doc["skins"][0]["joints"]), 32)
        self.assertEqual(len(doc["meshes"]), 1)

    def test_replacement_keeps_identity(self):
        path, _, _ = self.make_ped_reference()
        templates.create(bpy.context, "ignored_name", str(path), False)
        root = gtasa_data.root_object()
        self.assertEqual(root.name, "reference")
        self.assertEqual(gtasa_data.get(root, ("legacyId",)), 7)

    def test_vehicle_reference_sets_based_on_without_id(self):
        path = self.path("vehicles/my_pack", "testcar")
        glb_file.write(str(path), {"asset": {"version": "2.0"},
                       "scenes": [{"nodes": [0]}], "scene": 0,
                       "nodes": [{"name": "testcar", "extras": {"gtasa": {
                           "role": "root", "legacyId": 411, "vehicleType": "automobile"}}}]}, b"")
        templates.create(bpy.context, "own_car", str(path))
        data = gtasa_data.read(gtasa_data.root_object())
        self.assertEqual(data["basedOn"], "vehicles/my_pack/testcar")
        self.assertNotIn("legacyId", data)

    def test_invalid_name_has_no_side_effects(self):
        for name in ("", "../bad", "bad name", "a" * 22, "bad,", "bad.", "CON", "lpt1.x"):
            with self.subTest(name=name), self.assertRaises(ValueError):
                templates.create(bpy.context, name)
        self.assertEqual(templates.snapshot(), self.before)
        self.assertEqual(bpy.context.scene, self.scene)

    def test_bad_reference_does_not_create_scene(self):
        path = self.path("peds")
        path.write_bytes(b"not a glb")
        with self.assertRaises((ValueError, OSError)):
            templates.create(bpy.context, "own_ped", str(path))
        self.assertEqual(templates.snapshot(), self.before)

    def test_ambiguous_root_rejected_before_import(self):
        path = self.path("objects")
        node = {"extras": {"gtasa": {"role": "root"}}}
        glb_file.write(str(path), {"asset": {"version": "2.0"}, "nodes": [node, node]}, b"")
        with self.assertRaisesRegex(ValueError, "exactly one"):
            templates.create(bpy.context, "own_object", str(path))
        self.assertEqual(templates.snapshot(), self.before)

    def test_malformed_node_metadata_is_rejected_before_import(self):
        path = self.path("objects")
        for node in (None, {"extras": None}, {"extras": {"gtasa": []}}):
            glb_file.write(str(path), {"asset": {"version": "2.0"}, "nodes": [node]}, b"")
            with self.subTest(node=node), self.assertRaises(ValueError):
                templates.create(bpy.context, "own_object", str(path))
        self.assertEqual(templates.snapshot(), self.before)

    def test_import_failure_rolls_back_created_data_and_context(self):
        path, _, _ = self.make_ped_reference()
        before = templates.snapshot()
        def fail(path):
            mesh = bpy.data.meshes.new("failed import mesh")
            obj = bpy.data.objects.new("failed import object", mesh)
            bpy.context.scene.collection.objects.link(obj)
            bpy.data.images.new("failed import image", width=2, height=2)
            raise RuntimeError("forced import failure")
        with mock.patch.object(templates, "import_reference", side_effect=fail):
            with self.assertRaisesRegex(RuntimeError, "forced import"):
                templates.create(bpy.context, "own_ped", str(path))
        self.assertEqual(templates.snapshot(), before)
        self.assertEqual(bpy.context.scene, self.scene)
        self.assertEqual(bpy.context.window_manager.gtasa_category, "NONE")

    def test_unsupported_new_identity_rejected(self):
        path = self.path("clothes/models")
        glb_file.write(str(path), {"asset": {"version": "2.0"}, "nodes": [
            {"extras": {"gtasa": {"role": "root"}}}]}, b"")
        with self.assertRaisesRegex(ValueError, "keep the existing"):
            templates.create(bpy.context, "own_clothes", str(path))
        self.assertEqual(templates.snapshot(), self.before)


if __name__ == "__main__":
    result = unittest.TextTestRunner(verbosity=2).run(
        unittest.defaultTestLoader.loadTestsFromTestCase(TemplateTests))
    if not result.wasSuccessful():
        raise RuntimeError("Blender template tests failed")
