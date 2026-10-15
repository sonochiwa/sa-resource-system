"""Check geometry compaction without changing bindings, images or aliases."""

import copy
import importlib
import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from blender_ped_parts import ADDON_MODULE

storage = importlib.import_module(ADDON_MODULE + ".geometry_storage")
streams = importlib.import_module(ADDON_MODULE + ".topology_streams")
shared = importlib.import_module(ADDON_MODULE + ".shared_faces")
glb = importlib.import_module(ADDON_MODULE + ".glb_file")


class StorageTests(unittest.TestCase):
    def setUp(self):
        self.doc = {"buffers": [{"byteLength": 0}], "bufferViews": [], "accessors": [],
                    "nodes": [{"name": "own root", "children": [1]}, {"mesh": 0, "skin": 0}],
                    "meshes": [{"primitives": [{"attributes": {}}]}], "skins": [{"joints": [0]}]}
        self.binary = bytearray()
        self.item = streams.primitive(self.doc)
        for key, values in (("POSITION", [(0, 0, 0), (1, 0, 0), (0, 1, 0)]),
                            ("NORMAL", [(0, 0, 1)] * 3)):
            self.item["attributes"][key] = shared._add_accessor(self.doc, self.binary,
                {"componentType": 5126, "type": "VEC3"}, [struct.pack("<3f", *row) for row in values])
        self.item["indices"] = shared._add_indices(self.doc, self.binary, [[0, 1, 2]], 3)
        self.doc["skins"][0]["inverseBindMatrices"] = shared._add_accessor(self.doc, self.binary,
            {"componentType": 5126, "type": "MAT4"}, [struct.pack("<16f", *range(16))])
        view = len(self.doc["bufferViews"])
        self.doc["bufferViews"].append({"buffer": 0, "byteOffset": len(self.binary), "byteLength": 7})
        self.binary.extend(b"OWN PNG")
        self.doc["images"] = [{"bufferView": view, "mimeType": "image/png"}]
        self.doc["textures"] = [{"extensions": {"MSFT_texture_dds": {"source": 0}}}]
        self.doc["buffers"][0]["byteLength"] = len(self.binary)

    def rows(self):
        return streams.rows(self.doc, self.binary, self.item)

    def write(self, rows=None, triangles=None):
        streams.write(self.doc, self.binary, (rows if rows is not None else self.rows(),
                                              triangles if triangles is not None else [[0, 1, 2]]))

    def test_repeated_updates_keep_size_slots_bindings_and_image_bytes(self):
        sizes = []
        nodes, skins = copy.deepcopy(self.doc["nodes"]), copy.deepcopy(self.doc["skins"])
        bind = shared._rows(self.doc, self.binary, skins[0]["inverseBindMatrices"])
        for number in range(4):
            rows = self.rows()
            rows["POSITION"][0] = struct.pack("<3f", number + 2, 0, 0)
            self.write(rows)
            sizes.append((len(self.binary), len(self.doc["accessors"]), len(self.doc["bufferViews"])))
            self.assertEqual(self.doc["nodes"], nodes)
            self.assertEqual(self.doc["skins"], skins)
            self.assertEqual(shared._rows(self.doc, self.binary, skins[0]["inverseBindMatrices"]), bind)
            self.assertEqual(glb.view_bytes(self.doc, self.binary, self.doc["images"][0]["bufferView"]), b"OWN PNG")
        self.assertEqual(len(set(sizes)), 1)

    def test_shared_accessor_splits_once_and_keeps_other_channel(self):
        self.item["attributes"]["_OWN_A"] = self.item["attributes"]["NORMAL"]
        original = self.rows()["NORMAL"]
        slots = []
        for number in range(3):
            rows = self.rows()
            rows["_OWN_A"][0] = struct.pack("<3f", number + 2, 0, 0)
            self.write(rows)
            self.assertEqual(self.rows()["NORMAL"], original)
            self.assertNotEqual(self.item["attributes"]["_OWN_A"], self.item["attributes"]["NORMAL"])
            slots.append((len(self.binary), len(self.doc["accessors"])))
        self.assertEqual(len(set(slots)), 1)

    def test_historical_orphans_release_payload_without_renumbering_bind(self):
        old = self.doc["skins"][0]["inverseBindMatrices"]
        shared._add_accessor(self.doc, self.binary, {"componentType": 5126, "type": "VEC3"},
                             [b"\0" * 12] * 100)
        size = len(self.binary)
        storage.compact(self.doc, self.binary)
        self.assertLess(len(self.binary), size - 1000)
        self.assertEqual(self.doc["skins"][0]["inverseBindMatrices"], old)

    def test_interleaved_other_stream_remains_exact(self):
        self.binary.extend(b"\0" * (-len(self.binary) % 4))
        view = len(self.doc["bufferViews"])
        offset = len(self.binary)
        values = [struct.pack("<6f", i, 0, 0, 0, 0, 1) for i in range(3)]
        self.binary.extend(b"".join(values))
        self.doc["bufferViews"].append({"buffer": 0, "byteOffset": offset,
                                         "byteLength": 72, "byteStride": 24})
        for key, start in (("POSITION", 0), ("NORMAL", 12)):
            self.doc["accessors"][self.item["attributes"][key]].update(bufferView=view, byteOffset=start)
        normal = self.rows()["NORMAL"]
        rows = self.rows()
        rows["POSITION"][0] = struct.pack("<3f", 8, 0, 0)
        self.write(rows)
        self.assertEqual(self.rows()["NORMAL"], normal)
        self.assertEqual(self.rows()["POSITION"], rows["POSITION"])

    def test_unknown_extension_or_extras_keep_source_payload(self):
        for key, value in (("extensions", {"OWN_opaque": {"accessor": 0}}),
                           ("extras", {"opaque": {"bufferView": 0}})):
            with self.subTest(key=key):
                self.doc[key] = value
                before = bytes(self.binary)
                rows = self.rows()
                rows["POSITION"][0] = struct.pack("<3f", 6, 0, 0)
                self.write(rows)
                self.assertEqual(self.binary[:len(before)], before)
                self.assertEqual(self.doc[key], value)
                self.doc.pop(key)

    def test_opaque_scalar_metadata_is_not_interpreted(self):
        for value in (None, 3, "own", [0]):
            self.doc["extras"] = value
            self.assertFalse(storage.eligible(self.doc))

    def test_index_changes_reuse_private_slot_and_unchanged_indices_do_not_append(self):
        slot = self.item["indices"]
        self.write(triangles=[[2, 1, 0]])
        self.assertEqual(self.item["indices"], slot)
        self.assertEqual(shared._indices(self.doc, self.binary, self.item, 3), [2, 1, 0])
        size = len(self.binary)
        self.write(triangles=[[2, 1, 0]])
        self.assertEqual(len(self.binary), size)

    def test_animation_and_morph_accessor_references_are_retained(self):
        self.doc["animations"] = [{"samplers": [{"input": 0, "output": 1}]}]
        self.item["targets"] = [{"POSITION": 0}]
        counts = storage.references(self.doc)
        self.assertEqual(counts[0], 3)
        self.assertEqual(counts[1], 2)

    def test_external_and_multiple_buffers_disable_repacking(self):
        self.doc["buffers"][0]["uri"] = "own.bin"
        self.assertFalse(storage.eligible(self.doc))
        self.doc["buffers"][0].pop("uri")
        self.doc["buffers"].append({"byteLength": 0})
        self.assertFalse(storage.eligible(self.doc))


if __name__ == "__main__":
    unittest.main(argv=[sys.argv[0]])
