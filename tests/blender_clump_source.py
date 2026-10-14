"""Guard complete-scene source retention without game assets."""

import importlib
import hashlib
import json
import sys
import tempfile
import unittest
from pathlib import Path

import bpy

sys.path.insert(0, str(Path(__file__).resolve().parent))
from blender_ped_parts import ADDON_MODULE
clump = importlib.import_module(ADDON_MODULE + ".clump_source")
glb = importlib.import_module(ADDON_MODULE + ".glb_file")


class ClumpSourceTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.path = Path(self.temp.name) / "own.glb"
        self.scene = bpy.data.scenes.new("own clump retention")
        self.addCleanup(lambda: bpy.data.scenes.remove(self.scene))

    def document(self, extra=None):
        return {"asset": {"version": "2.0"}, "nodes": [{"name": "own", "translation": [0, 0, 0]}],
                "scenes": [{"nodes": [0], **({"extras": extra} if extra else {})}]}

    def record(self):
        text = bpy.data.texts.new("own source fixture")
        self.addCleanup(lambda: bpy.data.texts.remove(text))
        import base64
        text.from_string(json.dumps({"signature": clump.signature(self.path),
                                     "source_hash": hashlib.sha256(b"own original bytes").hexdigest(),
                                     "source": base64.b64encode(b"own original bytes").decode()}))
        self.scene[clump.SOURCE] = text.name

    def test_private_source_reference_does_not_change_signature(self):
        glb.write(str(self.path), self.document(), b"")
        expected = clump.signature(self.path)
        glb.write(str(self.path), self.document({clump.SOURCE: "own reference"}), b"")
        self.assertEqual(clump.signature(self.path), expected)

    def test_unchanged_export_restores_source(self):
        glb.write(str(self.path), self.document(), b"")
        self.record()
        self.assertTrue(clump.restore(self.path, self.scene))
        self.assertEqual(self.path.read_bytes(), b"own original bytes")

    def test_edited_export_is_not_overwritten(self):
        glb.write(str(self.path), self.document(), b"")
        self.record()
        document = self.document({clump.SOURCE: "own reference"})
        document["nodes"][0]["translation"][0] = 1
        glb.write(str(self.path), document, b"")
        self.assertFalse(clump.restore(self.path, self.scene))
        exported, _ = glb.read(str(self.path))
        self.assertEqual(exported["nodes"][0]["translation"][0], 1)
        self.assertNotIn(clump.SOURCE, exported["scenes"][0]["extras"])

    def test_nonempty_scene_disables_source_note(self):
        self.assertFalse(clump.note("unused.glb", self.scene, None, False))
        self.assertEqual(self.scene[clump.SOURCE], "")

    def test_binary_edit_changes_signature(self):
        glb.write(str(self.path), self.document(), b"own1")
        expected = clump.signature(self.path)
        glb.write(str(self.path), self.document(), b"own2")
        self.assertNotEqual(clump.signature(self.path), expected)

    def test_corrupt_source_does_not_replace_destination(self):
        glb.write(str(self.path), self.document(), b"")
        original = self.path.read_bytes()
        self.record()
        text = bpy.data.texts[self.scene[clump.SOURCE]]
        saved = json.loads(text.as_string())
        saved["source_hash"] = "corrupted"
        text.from_string(json.dumps(saved))
        with self.assertRaisesRegex(ValueError, "corrupt"):
            clump.restore(self.path, self.scene)
        self.assertEqual(self.path.read_bytes(), original)


if __name__ == "__main__":
    unittest.main(argv=[sys.argv[0]])
