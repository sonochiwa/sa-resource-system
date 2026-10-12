"""Run with Blender --factory-startup -b --python-exit-code 1 --python this_file.

Uses generated geometry only. Build ResourceConverter before running.
"""

import subprocess
import importlib
import os
import sys
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace

import bpy
from mathutils import Vector

ROOT = Path(__file__).resolve().parents[1]
ADDON_MODULE = os.environ.get("RS_TEST_ADDON_MODULE", "resource_system")
if ADDON_MODULE == "resource_system":
    sys.path.insert(0, str(ROOT / "extras" / "blender"))
bpy.ops.preferences.addon_enable(module=ADDON_MODULE)

checker, glb_file, gtasa_data, ped_parts = (
    importlib.import_module(ADDON_MODULE + "." + name)
    for name in ("checker", "glb_file", "gtasa_data", "ped_parts"))
if os.environ.get("RS_TEST_ADDON_DIRECTORY"):
    installed = Path(importlib.import_module(ADDON_MODULE).__file__).resolve().parent
    assert installed == Path(os.environ["RS_TEST_ADDON_DIRECTORY"]).resolve(), installed
    print("INSTALLED ADDON CHECKED:", installed)

# Public ped bone hierarchy (format.md 6.1); no game asset is needed.
BONES = [(0, None), (1, 0), (2, 1), (3, 2), (4, 3), (5, 4), (8, 5), (6, 5), (7, 5),
         (31, 4), (32, 31), (33, 32), (34, 33), (35, 34), (36, 35),
         (21, 4), (22, 21), (23, 22), (24, 23), (25, 24), (26, 25),
         (302, 3), (301, 3), (201, 2), (41, 1), (42, 41), (43, 42), (44, 43),
         (51, 1), (52, 51), (53, 52), (54, 53)]


def make_rig(scene):
    data = bpy.data.armatures.new("ped skeleton")
    rig = bpy.data.objects.new("ped", data)
    scene.collection.objects.link(rig)
    rig.select_set(True)
    bpy.context.view_layer.objects.active = rig
    bpy.ops.object.mode_set(mode="EDIT")
    for bone_id, parent_id in BONES:
        bone = data.edit_bones.new("bone_%d" % bone_id)
        parent = data.edit_bones.get("bone_%d" % parent_id) if parent_id is not None else None
        bone.head = parent.tail if parent else (0, 0, 0)
        bone.tail = bone.head + Vector((0, 0, .1))
        bone.parent = parent
    bpy.ops.object.mode_set(mode="OBJECT")
    for bone_id, _ in BONES:
        gtasa_data.write(data.bones["bone_%d" % bone_id], {"boneId": bone_id})
    gtasa_data.write(rig, {"role": "root", "loadedByName": True})
    return rig


def make_part(scene, rig, name):
    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata([(0, 0, 0), (1, 0, 0), (0, 1, 0)], [], [(0, 1, 2)])
    obj = bpy.data.objects.new(name, mesh)
    scene.collection.objects.link(obj)
    obj.parent = rig
    obj.modifiers.new("skin", "ARMATURE").object = rig
    obj.vertex_groups.new(name="bone_0").add([0, 1, 2], 1, "REPLACE")
    return obj


class PedPartsTests(unittest.TestCase):
    def setUp(self):
        if bpy.context.object and bpy.context.object.mode != "OBJECT":
            bpy.ops.object.mode_set(mode="OBJECT")
        for obj in list(bpy.data.objects):
            bpy.data.objects.remove(obj, do_unlink=True)
        for collection in list(bpy.data.collections):
            bpy.data.collections.remove(collection)
        self.scene = bpy.context.scene
        self.rig = make_rig(self.scene)
        self.parts = [make_part(self.scene, self.rig, name) for name in ("body", "jacket")]
        bpy.context.window_manager.gtasa_category = "peds"
        self.folder = tempfile.TemporaryDirectory(prefix="rs_blender_ped_")
        self.path = Path(self.folder.name) / "peds" / "ped.glb"
        self.path.parent.mkdir()
        self.addCleanup(self.folder.cleanup)

    def export(self):
        return bpy.ops.export_scene.gtasa_glb(filepath=str(self.path), validate=False)

    def reject(self, text):
        findings = checker.check_scene(self.scene)
        self.assertTrue(any(level == "ERROR" and text in message
                            for level, _, message in findings), findings)
        try:
            result = self.export()
        except RuntimeError:
            result = {"CANCELLED"}
        self.assertEqual(result, {"CANCELLED"})
        self.assertFalse(self.path.exists())

    def test_export_hidden_parts_and_exclude_foreign_scene_and_helpers(self):
        helper = make_part(self.scene, self.rig, "bone display")
        special = bpy.data.collections.new("glTF_not_exported")
        self.scene.collection.children.link(special)
        special.objects.link(helper)
        other = bpy.data.scenes.new("other ped scene")
        make_part(other, self.rig, "foreign part")
        self.parts[1].hide_set(True)
        self.parts[1].select_set(False)
        self.assertEqual(len(ped_parts.parts(self.scene)), 2)
        self.assertEqual(self.export(), {"FINISHED"})
        document, _ = glb_file.read(str(self.path))
        meshes = [n for n in document["nodes"] if "mesh" in n and "skin" in n]
        self.assertEqual({n["name"] for n in meshes}, {"body", "jacket"})
        self.assertTrue(self.parts[1].hide_get())
        self.assertFalse(self.parts[1].select_get())
        self.assertFalse(any(c.name.startswith("GTA SA ped export") for c in bpy.data.collections))
        converter = ROOT / "build" / "ResourceConverter.exe"
        self.assertTrue(converter.is_file(), "build ResourceConverter before running")
        result = subprocess.run([str(converter), "validate", str(self.path)],
                                capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_missing_armature(self):
        self.parts[1].modifiers[0].object = None
        self.reject("Armature modifier")

    def test_foreign_scene_material_does_not_block_export(self):
        other = bpy.data.scenes.new("other scene with unfinished materials")
        foreign = make_part(other, self.rig, "foreign part")
        material = bpy.data.materials.new("foreign invalid paint")
        gtasa_data.write(material, {"paint": "invalid"})
        foreign.data.materials.append(material)
        self.assertFalse(any(level == "ERROR" and subject == material.name
                             for level, subject, _ in checker.check_scene(self.scene)))
        self.assertEqual(self.export(), {"FINISHED"})
        document, _ = glb_file.read(str(self.path))
        self.assertNotIn(material.name, [entry.get("name") for entry in document.get("materials", [])])

    def test_shared_material_is_still_checked(self):
        other = bpy.data.scenes.new("other scene sharing a material")
        foreign = make_part(other, self.rig, "foreign part")
        material = bpy.data.materials.new("shared invalid paint")
        gtasa_data.write(material, {"paint": "invalid"})
        foreign.data.materials.append(material)
        self.parts[0].data.materials.append(material)
        self.reject("paint 'invalid'")

    def test_variant_material_is_still_checked(self):
        preferences = bpy.context.preferences.addons["io_scene_gltf2"].preferences
        if not preferences.KHR_materials_variants_ui:
            preferences.KHR_materials_variants_ui = True
        self.parts[0].data.materials.append(bpy.data.materials.new("base material"))
        material = bpy.data.materials.new("invalid variant paint")
        gtasa_data.write(material, {"paint": "invalid"})
        variant = self.parts[0].data.gltf2_variant_mesh_data.add()
        variant.material_slot_index = 0
        variant.material = material
        self.reject("paint 'invalid'")

    def test_different_armature(self):
        other = self.rig.copy()
        other.data = self.rig.data.copy()
        gtasa_data.remove(other, ("role",))
        self.scene.collection.objects.link(other)
        self.parts[1].modifiers[0].object = other
        self.reject("same armature")

    def test_duplicate_armature_modifier(self):
        self.parts[1].modifiers.new("second skin", "ARMATURE").object = self.rig
        self.reject("Armature modifier")

    def test_duplicate_bone_id(self):
        gtasa_data.put(self.rig.data.bones["bone_1"], ("boneId",), 0)
        self.reject("32 stock")

    def test_mesh_flags(self):
        gtasa_data.put(self.parts[1].data, ("lit",), False)
        self.reject("matching normals")

    def test_different_bone_parent(self):
        self.parts[1].parent_type = "BONE"
        self.parts[1].parent_bone = "bone_0"
        self.reject("nearest bone parent")

    def test_unweighted_vertex(self):
        self.parts[1].vertex_groups[0].remove([0])
        self.reject("positive weight")

    def test_nonfinite_coordinates_cancel_export(self):
        # Blender clamps infinities assigned through RNA, but retains NaN.
        self.parts[1].data.vertices[0].co.x = float("nan")
        self.reject("vertex 0 has non-finite coordinates")

    def test_invalid_bone_weights(self):
        # Blender clamps some values assigned through its API. Exercise the
        # shared check with raw values as stored in a damaged mesh instead.
        for weight in (-1.0, float("nan"), float("inf"), -float("inf")):
            with self.subTest(weight=weight):
                vertex = SimpleNamespace(groups=[SimpleNamespace(group=0, weight=1.0),
                                                  SimpleNamespace(group=0, weight=weight)])
                obj = SimpleNamespace(name="cap", data=SimpleNamespace(vertices=[vertex]),
                                      vertex_groups=[SimpleNamespace(index=0, name="bone_0")])
                findings = []
                ped_parts.check_weights(obj, self.rig, findings)
                self.assertIn(("ERROR", "cap", "1 vertices have negative or non-finite bone weights"),
                              findings)

    def test_non_bone_group_does_not_supply_weights(self):
        self.parts[1].vertex_groups[0].remove([0])
        self.parts[1].vertex_groups.new(name="selection only").add([0], 1, "REPLACE")
        self.reject("positive weight")

    def test_nan_weight_cancels_export(self):
        # A valid weight must not hide a corrupt influence on another bone.
        self.parts[1].vertex_groups.new(name="bone_5").add([0], float("nan"), "REPLACE")
        self.reject("negative or non-finite bone weights")

    def test_vertex_limit(self):
        mesh = bpy.data.meshes.new("too many vertices")
        mesh.from_pydata([(0, 0, 0)] * 65536, [], [])
        self.parts[1].data = mesh
        self.reject("limit is 65535")

    def test_disconnected_skeleton(self):
        bpy.context.view_layer.objects.active = self.rig
        bpy.ops.object.mode_set(mode="EDIT")
        self.rig.data.edit_bones["bone_1"].parent = None
        bpy.ops.object.mode_set(mode="OBJECT")
        self.reject("one root bone")

    def test_transformed_part_warns_and_exports_valid_skin(self):
        self.parts[1].location.x = 2
        bpy.context.view_layer.update()
        self.assertTrue(any(level == "WARNING" and "apply mesh transforms" in message
                            for level, _, message in checker.check_scene(self.scene)))
        self.assertEqual(self.export(), {"FINISHED"})
        result = subprocess.run([str(ROOT / "build" / "ResourceConverter.exe"),
                                 "validate", str(self.path)], capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_boolean_bone_id(self):
        gtasa_data.put(self.rig.data.bones["bone_1"], ("boneId",), True)
        self.reject("32 stock")

    def test_invalid_scene_preserves_existing_file(self):
        original = b"existing export must survive a rejected scene"
        self.path.write_bytes(original)
        self.parts[1].modifiers[0].object = None
        try:
            result = self.export()
        except RuntimeError:
            result = {"CANCELLED"}
        self.assertEqual(result, {"CANCELLED"})
        self.assertEqual(self.path.read_bytes(), original)

    def test_four_parts_with_head_accessory(self):
        make_part(self.scene, self.rig, "shoes")
        cap = make_part(self.scene, self.rig, "cap")
        cap.vertex_groups[0].remove([0, 1, 2])
        cap.vertex_groups.new(name="bone_5").add([0, 1, 2], 1, "REPLACE")
        self.assertEqual(self.export(), {"FINISHED"})
        document, _ = glb_file.read(str(self.path))
        self.assertEqual(len([n for n in document["nodes"] if "mesh" in n and "skin" in n]), 4)
        result = subprocess.run([str(ROOT / "build" / "ResourceConverter.exe"),
                                 "validate", str(self.path)], capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)


if __name__ == "__main__":
    suite = unittest.defaultTestLoader.loadTestsFromTestCase(PedPartsTests)
    if not unittest.TextTestRunner(verbosity=2).run(suite).wasSuccessful():
        raise RuntimeError("Blender ped part tests failed")
