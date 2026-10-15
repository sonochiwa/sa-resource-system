"""Check UV transfer, shared-corner guards and failure restoration."""

import copy
import importlib
from pathlib import Path
import struct
import sys
from types import SimpleNamespace as Item
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent))
from blender_ped_parts import ADDON_MODULE

uv = importlib.import_module(ADDON_MODULE + ".clump_uv")


class Layers(list):
    @property
    def active(self):
        return self[0] if self else None


class UvTests(unittest.TestCase):
    def setUp(self):
        self.layer = Item(name="own UV", data=[Item(uv=[.2, .3]), Item(uv=[.2, .3]), Item(uv=[.1, .4])])
        self.obj = Item(data=Item(uv_layers=Layers([self.layer]),
                                 loops=[Item(vertex_index=i) for i in (0, 0, 1)]))
        self.record = {"accessor": 0, "vertices": [2, 0], "uv": uv.snapshot(self.obj)}
        self.document = {"accessors": [{"count": 3}, {"count": 3, "componentType": 5126,
                         "type": "VEC2", "bufferView": 0, "byteOffset": 4}],
                         "meshes": [{"primitives": [{"attributes": {"JOINTS_0": 2, "TEXCOORD_0": 1}}]}],
                         "bufferViews": [{"byteOffset": 4, "byteStride": 16}]}

    def edit(self, value):
        for item in self.layer.data[:2]:
            item.uv = list(value)

    def test_unchanged_data_needs_no_stream_rewrite(self):
        self.assertEqual(uv.changes(self.obj, self.record, self.document), {})

    def test_uv_edit_keeps_source_identity_and_flips_v(self):
        self.edit([.5, .25])
        self.assertEqual(uv.changes(self.obj, self.record, self.document),
                         {"accessor": 1, "values": {2: [.5, .75]}})

    def test_conflicting_corners_do_not_overwrite_a_shared_source_point(self):
        self.layer.data[0].uv = [.5, .25]
        self.assertIsNone(uv.changes(self.obj, self.record, self.document))

    def test_nonfinite_authored_uv_is_reported(self):
        self.edit([float("inf"), 0])
        with self.assertRaisesRegex(ValueError, "non-finite"):
            uv.changes(self.obj, self.record, self.document)

    def test_added_layer_does_not_pass_the_single_layer_guard(self):
        self.obj.data.uv_layers.append(Item(name="own second"))
        self.assertIsNone(uv.changes(self.obj, self.record, self.document))

    def test_incompatible_source_stream_is_not_reinterpreted(self):
        self.edit([.5, .25])
        self.document["accessors"][1]["componentType"] = 5123
        self.assertIsNone(uv.changes(self.obj, self.record, self.document))

    def test_old_scene_record_uses_existing_export_guards(self):
        self.edit([.5, .25])
        del self.record["uv"]
        self.assertEqual(uv.changes(self.obj, self.record, self.document), {})

    def test_baseline_failure_restores_authored_uvs(self):
        self.edit([.5, .25])
        current = copy.deepcopy(uv.snapshot(self.obj))
        edits = uv.changes(self.obj, self.record, self.document)
        with self.assertRaisesRegex(RuntimeError, "own failure"):
            with uv.baseline(self.obj, self.record, edits):
                self.assertEqual(uv.snapshot(self.obj), self.record["uv"])
                raise RuntimeError("own failure")
        self.assertEqual(uv.snapshot(self.obj), current)

    def test_write_preserves_interleaved_bytes_and_updates_existing_bounds(self):
        binary = bytearray(b"x" * 64)
        for i in range(3):
            struct.pack_into("<2f", binary, 8 + 16 * i, i, i + 1)
        before = bytes(binary)
        accessor = self.document["accessors"][1]
        accessor.update({"min": [0, 1], "max": [2, 3]})
        uv.write(self.document, binary, {"accessor": 1, "values": {2: [-1, 4]}})
        self.assertEqual(binary[:40], before[:40])
        self.assertEqual(binary[48:], before[48:])
        self.assertEqual(struct.unpack_from("<2f", binary, 40), (-1, 4))
        self.assertEqual(accessor["min"], [-1, 1])
        self.assertEqual(accessor["max"], [1, 4])


if __name__ == "__main__":
    unittest.main(argv=[sys.argv[0]])
