"""Vehicle identity edits keep the checked source geometry and ordering."""

import copy
import importlib
from pathlib import Path
import json
import struct
import sys
import unittest
from unittest.mock import patch

import bpy

sys.path.insert(0, str(Path(__file__).resolve().parent))
import blender_clump_source as fixtures

data = importlib.import_module(fixtures.ADDON_MODULE + ".gtasa_data")
metadata = importlib.import_module(fixtures.ADDON_MODULE + ".model_metadata")


class VehicleIdentityTests(unittest.TestCase):
    setUp = fixtures.ClumpSourceTests.setUp
    import_generated_model = fixtures.ClumpSourceTests.import_generated_model

    def vehicle(self):
        self.import_generated_model(with_normals=True, root_data={
            "vehicleType": "trailer", "legacyId": 435, "legacyFlags": 0,
            "wheels": {"model": None, "scaleFront": .7, "scaleRear": .8}})
        return next(obj for obj in self.scene.objects if obj.type == "MESH")

    def new_identity(self, obj):
        current = data.read(obj)
        current.pop("legacyId")
        current["basedOn"] = "vehicles/own_reference"
        data.write(obj, current)

    def test_new_identity_preserves_complete_source_after_save(self):
        obj = self.vehicle()
        document, binary = fixtures.glb.read(self.path)
        self.new_identity(obj)
        expected = copy.deepcopy(document)
        expected["nodes"][0]["extras"]["gtasa"] = data.read(obj)
        bpy.ops.wm.save_as_mainfile(filepath=str(Path(self.temp.name) / "identity.blend"))
        output = Path(self.temp.name) / "new_vehicle.glb"
        self.assertEqual(bpy.ops.export_scene.gtasa_glb(
            filepath=str(output), validate=False), {"FINISHED"})
        actual, actual_binary = fixtures.glb.read(output)
        self.assertEqual(actual, expected)
        self.assertEqual(actual_binary, binary)

    def test_identity_and_position_keep_both_edits(self):
        obj = self.vehicle()
        self.new_identity(obj)
        obj.data.vertices[0].co.x = .5
        output = Path(self.temp.name) / "identity_position.glb"
        self.assertEqual(bpy.ops.export_scene.gtasa_glb(
            filepath=str(output), validate=False), {"FINISHED"})
        expected, binary = fixtures.glb.read(self.path)
        actual, actual_binary = fixtures.glb.read(output)
        expected["nodes"][0]["extras"]["gtasa"] = data.read(obj)
        for document in (expected, actual):
            document["accessors"][0].pop("min", None)
            document["accessors"][0].pop("max", None)
        changed = bytearray(binary)
        struct.pack_into("<f", changed, 0, .5)
        self.assertEqual(actual, expected)
        self.assertEqual(actual_binary, changed)

    def test_saved_wheel_record_accepts_identity_without_reimport(self):
        obj = self.vehicle()
        self.new_identity(obj)
        saved = json.loads(bpy.data.texts[self.scene[fixtures.clump.SOURCE]].as_string())
        saved["metadata"]["paths"] = [["wheels", "model"]]
        _, binary = fixtures.glb.read(self.path)

        def export(path):
            return bpy.ops.export_scene.gtasa_glb(filepath=str(path), validate=False), ()

        self.assertTrue(metadata.restore(self.path, self.scene, saved, export))
        actual, actual_binary = fixtures.glb.read(self.path)
        self.assertEqual(actual["nodes"][0]["extras"]["gtasa"], data.read(obj))
        self.assertEqual(actual_binary, binary)

    def test_unrelated_vehicle_metadata_does_not_use_identity_shortcut(self):
        obj = self.vehicle()
        self.new_identity(obj)
        data.put(obj, ("legacyFlags",), 1)
        saved = json.loads(bpy.data.texts[self.scene[fixtures.clump.SOURCE]].as_string())
        self.assertFalse(metadata.restore(self.path, self.scene, saved, lambda _: None))
        self.assertEqual(data.get(obj, ("legacyFlags",)), 1)
        self.assertEqual(data.get(obj, ("basedOn",)), "vehicles/own_reference")

    def test_failed_export_keeps_current_identity_and_source(self):
        obj = self.vehicle()
        self.new_identity(obj)
        current = data.read(obj)
        reference = self.scene[fixtures.clump.SOURCE]
        saved = json.loads(bpy.data.texts[reference].as_string())
        raw = self.path.read_bytes()
        with patch.object(metadata, "retained_data", side_effect=RuntimeError("own failure")):
            with self.assertRaisesRegex(RuntimeError, "own failure"):
                metadata.restore(self.path, self.scene, saved, lambda _: None)
        self.assertEqual(data.read(obj), current)
        self.assertEqual(self.scene[fixtures.clump.SOURCE], reference)
        self.assertEqual(self.path.read_bytes(), raw)


if __name__ == "__main__":
    unittest.main(argv=[sys.argv[0]])
