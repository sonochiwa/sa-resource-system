"""Inject damaged decoded normals to check the guarded fan repair."""

import importlib
from pathlib import Path
import sys
from types import SimpleNamespace as Item
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parent))
from blender_ped_parts import ADDON_MODULE

fans = importlib.import_module(ADDON_MODULE + ".normal_fans")


class NormalFanTests(unittest.TestCase):
    def mesh(self, broken=True):
        mesh = Item(vertices=[0, 1, 2], loops=[Item(vertex_index=i) for i in range(3)],
                    edges=[Item(vertices=indices, use_edge_sharp=False) for indices in ((0, 1), (1, 2), (2, 0))],
                    corner_normals=[Item(vector=[0, 0, 0] if broken and i == 0 else [0, 0, 1])
                                    for i in range(3)])
        def set_normals(values):
            mesh.corner_normals = [Item(vector=value) for value in values]
        mesh.normals_split_custom_set = set_normals
        return mesh

    def test_damaged_fan_splits_adjacent_edges_and_restores_directions(self):
        mesh = self.mesh()
        self.assertEqual(fans.repair(mesh, [[0, 0, 2]] * 3), 1)
        self.assertEqual([edge.use_edge_sharp for edge in mesh.edges], [True, False, True])
        self.assertEqual([value.vector for value in mesh.corner_normals], [[0, 0, 1]] * 3)

    def test_valid_normals_leave_smoothing_unchanged(self):
        mesh = self.mesh(False)
        self.assertEqual(fans.repair(mesh, [[0, 0, 1]] * 3), 0)
        self.assertFalse(any(edge.use_edge_sharp for edge in mesh.edges))

    def test_missing_zero_and_nonfinite_normal_records_are_not_repaired(self):
        for values in ([], [[0, 0, 0]] * 3, [[float("nan"), 0, 1]] * 3):
            mesh = self.mesh()
            self.assertEqual(fans.repair(mesh, values), 0)
            self.assertFalse(any(edge.use_edge_sharp for edge in mesh.edges))

    def test_unrecoverable_directions_report_failure(self):
        mesh = self.mesh()
        mesh.normals_split_custom_set = lambda values: None
        with self.assertRaisesRegex(ValueError, "custom normals"):
            fans.repair(mesh, [[0, 0, 1]] * 3)

    def test_import_failure_restores_both_hooks(self):
        from io_scene_gltf2.blender.imp import mesh
        create, smooth = mesh.create_mesh, mesh.set_poly_smoothing
        with self.assertRaisesRegex(RuntimeError, "own failure"):
            with fans.captured():
                self.assertIsNot(mesh.create_mesh, create)
                self.assertIsNot(mesh.set_poly_smoothing, smooth)
                raise RuntimeError("own failure")
        self.assertIs(mesh.create_mesh, create)
        self.assertIs(mesh.set_poly_smoothing, smooth)


if __name__ == "__main__":
    unittest.main(argv=[sys.argv[0]])
