"""Repair nonunit Blender custom normals by separating damaged smooth fans."""

from contextlib import contextmanager

import numpy as np


def repair(mesh, normals):
    wanted = np.asarray(normals, dtype=float)
    if wanted.shape != (len(mesh.vertices), 3) or not len(mesh.loops):
        return 0
    lengths = np.linalg.norm(wanted, axis=1)
    if not np.isfinite(wanted).all() or np.any(lengths == 0):
        return 0
    wanted = wanted / lengths[:, None]
    actual = np.asarray([list(value.vector) for value in mesh.corner_normals])
    lengths = np.linalg.norm(actual, axis=1)
    visible = np.ones(len(mesh.loops), dtype=bool)
    for face in mesh.polygons:
        if face.area == 0:
            visible[list(face.loop_indices)] = False
    damaged = visible & (~np.isfinite(actual).all(axis=1) | (np.abs(lengths - 1) > .01))
    if not np.any(damaged):
        return 0
    vertices = {loop.vertex_index for loop, bad in zip(mesh.loops, damaged) if bad}
    for edge in mesh.edges:
        if any(vertex in vertices for vertex in edge.vertices):
            edge.use_edge_sharp = True
    mesh.normals_split_custom_set([wanted[loop.vertex_index].tolist() for loop in mesh.loops])
    actual = np.asarray([list(value.vector) for value in mesh.corner_normals])
    expected = wanted[[loop.vertex_index for loop in mesh.loops]]
    affected = visible & [loop.vertex_index in vertices for loop in mesh.loops]
    if (not np.isfinite(actual[visible]).all() or
            np.max(np.abs(actual[affected] - expected[affected])) > .0007):
        raise ValueError("Blender could not retain imported custom normals after splitting smooth fans")
    return len(vertices)


@contextmanager
def captured():
    from io_scene_gltf2.blender.imp import mesh as importer
    original_create, original_smooth = importer.create_mesh, importer.set_poly_smoothing
    pending = {}

    def smoothing(gltf, source, mesh, normals, loops):
        original_smooth(gltf, source, mesh, normals, loops)
        pending[mesh.as_pointer()] = np.asarray(normals).copy()

    def create(gltf, index, skin):
        mesh = original_create(gltf, index, skin)
        normals = pending.pop(mesh.as_pointer(), None)
        if normals is not None:
            repair(mesh, normals)
        return mesh

    importer.create_mesh, importer.set_poly_smoothing = create, smoothing
    try:
        yield
    finally:
        importer.create_mesh, importer.set_poly_smoothing = original_create, original_smooth
