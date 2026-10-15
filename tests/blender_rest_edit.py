"""Check rest deltas against generated reflected and sheared source frames."""

import copy
import importlib
from pathlib import Path
import struct
import sys
import unittest

import numpy as np
from mathutils import Matrix, Vector

sys.path.insert(0, str(Path(__file__).resolve().parent))
from blender_ped_parts import ADDON_MODULE

transform = importlib.import_module(ADDON_MODULE + ".rig_transform")
edit = importlib.import_module(ADDON_MODULE + ".rest_edit")
shared = importlib.import_module(ADDON_MODULE + ".shared_faces")


class RestTransformTests(unittest.TestCase):
    def fixture(self):
        local = [Matrix(((1, .2, 0, .1), (0, 1, 0, .2), (0, 0, -1, .3), (0, 0, 0, 1))),
                 Matrix.Translation((.4, .2, .1)) @ Matrix.Rotation(.3, 4, "X")]
        world = [local[0], local[0] @ local[1]]
        binds = []
        for value in local:
            t, r, _ = value.decompose()
            value = Matrix.Translation(t) @ r.to_matrix().to_4x4()
            binds.append(binds[-1] @ value if binds else value)
        source = {"nodes": [{"matrix": transform.flatten(local[0]), "children": [1], "name": "own0"},
                            {"matrix": transform.flatten(local[1]), "name": "own1"}],
                  "skins": [{"joints": [0, 1]}], "buffers": [{"byteLength": 0}],
                  "bufferViews": [], "accessors": []}
        binary = bytearray()
        index = shared._add_accessor(source, binary, {"componentType": 5126, "type": "MAT4"},
            [struct.pack("<16f", *transform.flatten(value.inverted())) for value in world])
        source["skins"][0]["inverseBindMatrices"] = index
        record = {"skin": 0, "identity": "own hint", "affine": {
            "joints": [0, 1], "names": ["own0", "own1"], "binds": [list(map(list, b)) for b in binds]}}
        # Source and Blender axes coincide here after explicit conjugation.
        conversion = transform.axes()
        record["affine"]["binds"] = [list(map(list, conversion @ b @ conversion.inverted())) for b in binds]
        record["affine"]["matrices"] = transform.imported_matrices(source, binary, record)
        saved = {name: {"matrix": value, "parent": None if i == 0 else "own0"}
                 for i, (name, value) in enumerate(zip(record["affine"]["names"], record["affine"]["binds"]))}
        _, rest = transform.imported_frames(source, binary, record)
        for name in saved:
            saved[name]["matrix"] = list(map(list, rest[name]))
        return source, binary, record, saved

    def test_rotation_and_translation_recover_authored_bind_pose(self):
        source, binary, record, saved = self.fixture()
        current = copy.deepcopy(saved)
        for i, name in enumerate(current):
            delta = Matrix.Translation((.01 * i, -.02, .03)) @ Matrix.Rotation(.2 + i * .1, 4, "Y")
            current[name]["matrix"] = list(map(list, delta @ Matrix(saved[name]["matrix"])))
        result = transform.apply(source, binary, record, saved, current)
        self.assertTrue(result["affine"]["rest"])
        self.assertEqual(result["identity"], record["identity"])
        rows = shared._rows(source, binary, source["skins"][0]["inverseBindMatrices"])
        conversion = transform.axes()
        inverse = [conversion @ transform.matrix(struct.unpack("<16f", row)) @ conversion.inverted()
                   for row in rows]
        actual = []
        for i in range(2):
            local = (inverse[i - 1] if i else Matrix.Identity(4)) @ inverse[i].inverted()
            t, r, _ = local.decompose()
            rigid = Matrix.Translation(t) @ r.to_matrix().to_4x4()
            actual.append(actual[-1] @ rigid if actual else rigid)
            np.testing.assert_allclose(result["affine"]["matrices"][i], actual[-1] @ inverse[i], atol=2e-6)
        _, rest = transform.imported_frames(source, binary, record)
        for name in current:
            np.testing.assert_allclose(rest[name], current[name]["matrix"], atol=3e-6, rtol=0)

    def test_source_affine_residual_survives_the_delta(self):
        source, binary, record, saved = self.fixture()
        previous = copy.deepcopy(source)
        current = copy.deepcopy(saved)
        current["own1"]["matrix"] = list(map(list,
            Matrix.Translation((.1, .2, .3)) @ Matrix(current["own1"]["matrix"])))
        transform.apply(source, binary, record, saved, current)
        for before, after in zip(previous["nodes"], source["nodes"]):
            np.testing.assert_allclose(transform.node_matrix(before).to_3x3(),
                                       transform.node_matrix(after).to_3x3(), atol=1e-6)
            self.assertEqual(before.get("children"), after.get("children"))
            self.assertEqual(before["name"], after["name"])

    def test_rotated_affine_frame_preserves_stretch_and_reflection(self):
        source, binary, record, saved = self.fixture()
        previous = copy.deepcopy(source)
        current = copy.deepcopy(saved)
        current["own0"]["matrix"] = list(map(list,
            Matrix.Rotation(.35, 4, "X") @ Matrix(current["own0"]["matrix"])))
        transform.apply(source, binary, record, saved, current)
        for before, after in zip(previous["nodes"], source["nodes"]):
            left = np.asarray(transform.node_matrix(before).to_3x3())
            right = np.asarray(transform.node_matrix(after).to_3x3())
            np.testing.assert_allclose(left.T @ left, right.T @ right, atol=2e-6)
            self.assertEqual(np.sign(np.linalg.det(left)), np.sign(np.linalg.det(right)))

    def test_missing_inverse_bind_rejects_transfer(self):
        source, binary, record, saved = self.fixture()
        source["skins"][0].pop("inverseBindMatrices")
        self.assertIsNone(transform.apply(source, binary, record, saved, saved))

    def test_correction_uses_serialized_bind_values(self):
        source, binary, record, saved = self.fixture()
        current = copy.deepcopy(saved)
        current["own1"]["matrix"] = list(map(list,
            Matrix.Rotation(.37, 4, "X") @ Matrix(current["own1"]["matrix"])))
        result = transform.apply(source, binary, record, saved, current)
        self.assertEqual(result["affine"]["matrices"], transform.imported_matrices(source, binary, record))

    def test_root_without_skeleton_anchor_keeps_original_bind_discrepancy(self):
        source, binary, record, saved = self.fixture()
        source["nodes"].append({"name": "own armature", "children": [0]})
        frame = Matrix.Rotation(.8, 4, "Z")
        source["nodes"][0]["matrix"] = transform.flatten(frame)
        rows = shared._rows(source, binary, source["skins"][0]["inverseBindMatrices"])
        inverse = [transform.matrix(struct.unpack("<16f", row)) for row in rows]
        local = inverse[0] @ inverse[1].inverted()
        t, r, _ = local.decompose()
        conversion = transform.axes()
        binds = [frame, frame @ Matrix.Translation(t) @ r.to_matrix().to_4x4()]
        record["affine"]["binds"] = [list(map(list, conversion @ b @ conversion.inverted())) for b in binds]
        for i, name in enumerate(saved):
            saved[name]["matrix"] = record["affine"]["binds"][i]
        _, rest = transform.imported_frames(source, binary, record)
        for name in saved:
            saved[name]["matrix"] = list(map(list, rest[name]))
        previous = copy.deepcopy(source)
        transform.apply(source, binary, record, saved, saved)
        for before, after in zip(previous["nodes"][:2], source["nodes"][:2]):
            np.testing.assert_allclose(transform.node_matrix(before), transform.node_matrix(after), atol=2e-6)

    def test_rest_structure_tolerates_only_transform_rounding(self):
        original = {"nodes": [{"name": "own", "translation": [0, 0, 0],
                               "extras": {"gtasa": {"lit": True, "boneId": 1}}}],
                    "skins": [{"joints": [0], "inverseBindMatrices": [struct.pack("<16f",
                        *transform.flatten(Matrix.Identity(4))).hex()]}]}
        current = copy.deepcopy(original)
        current["nodes"][0]["translation"][0] = 1e-7
        self.assertTrue(edit.matches(current, original))
        current["nodes"][0]["translation"][0] = .01
        self.assertFalse(edit.matches(current, original))
        current = copy.deepcopy(original)
        current["nodes"][0]["extras"] = {"gtasa": {"own": 1}}
        self.assertFalse(edit.matches(current, original))
        self.assertFalse(edit.matches(original, None))
        for key, value in (("lit", 1), ("boneId", 1.0)):
            current = copy.deepcopy(original)
            current["nodes"][0]["extras"]["gtasa"][key] = value
            self.assertFalse(edit.matches(current, original))

    def test_trs_matrix_keeps_gltf_quaternion_order(self):
        node = {"translation": [1, 2, 3], "rotation": [0, 0, 1, 0], "scale": [2, 3, 4]}
        value = transform.node_matrix(node)
        np.testing.assert_allclose(value @ Vector((1, 1, 1)), [-1, -1, 7], atol=1e-6)


if __name__ == "__main__":
    unittest.main(argv=[sys.argv[0]])
