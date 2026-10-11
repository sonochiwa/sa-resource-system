"""Headless Blender regression tests; generated meshes, no game files."""

import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

import bpy

sys.path.insert(0, str(Path(__file__).resolve().parent))
from blender_ped_parts import ROOT, make_part, make_rig
from resource_system import checker, gtasa_data, glb_file


class ClothingTests(unittest.TestCase):
    def setUp(self):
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

    def test_unweighted_vertex(self):
        self.parts[1].vertex_groups[0].remove([1])
        self.reject("no positive weight")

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


if __name__ == "__main__":
    suite = unittest.defaultTestLoader.loadTestsFromTestCase(ClothingTests)
    if not unittest.TextTestRunner(verbosity=2).run(suite).wasSuccessful():
        raise RuntimeError("Blender clothing tests failed")
