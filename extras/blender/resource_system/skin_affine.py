"""Undo the importer's weighted affine bind correction."""

from collections import Counter

import numpy as np

from . import clump_positions
from . import vertex_identity


def capture(gltf, index):
    from io_scene_gltf2.io.imp.gltf2_io_binary import BinaryData
    from mathutils import Matrix
    skin = gltf.data.skins[index]
    inverse = ([gltf.matrix_gltf_to_blender(value) for value in
                BinaryData.get_data_from_accessor(gltf, skin.inverse_bind_matrices)]
               if skin.inverse_bind_matrices is not None else
               [Matrix.Identity(4) for _ in skin.joints])
    matrices = np.asarray([gltf.vnodes[joint].bind_arma_mat @ bind
                           for joint, bind in zip(skin.joints, inverse)], dtype=np.float32)
    names = [gltf.vnodes[joint].blender_bone_name for joint in skin.joints]
    return {"names": names, "matrices": matrices.tolist(),
            "binds": [list(map(list, gltf.vnodes[joint].bind_arma_mat)) for joint in skin.joints],
            "joints": list(skin.joints)} if np.isfinite(matrices).all() else None


def owner(scene, record):
    obj = scene.objects.get(record["owner"])
    affine = record.get("affine")
    if (obj is None or affine is None or obj.data.shape_keys or obj.constraints or
            clump_positions.modifiers(obj) != record["modifiers"] or
            [group.name for group in obj.vertex_groups] != affine["names"]):
        return None
    return obj


def correction(affine, positive):
    matrix = np.zeros((4, 4), dtype=np.float32)
    total = np.float32(0)
    for joint, weight in positive:
        matrix += np.float32(weight) * np.asarray(affine["matrices"][joint], dtype=np.float32)
        total += np.float32(weight)
    matrix /= total
    try:
        inverse = np.linalg.inv(matrix[:3, :3])
    except np.linalg.LinAlgError as error:
        raise ValueError("Skin edit has a singular weighted bind correction") from error
    if not np.isfinite(matrix).all() or not np.isfinite(inverse).all():
        raise ValueError("Skin edit has a non-finite bind correction")
    return matrix, inverse


def source_values(affine, source):
    joints, weights = source
    positive = [(joint, weight) for joint, weight in zip(joints, weights) if weight > 0]
    if (len(joints) != 4 or len(weights) != 4 or not positive or
            any(not np.isfinite(weight) or weight < 0 for weight in weights) or
            any(joint < 0 or joint >= len(affine["matrices"]) for joint, _ in positive)):
        raise ValueError("Stored source skin has invalid bone weights or joints")
    return positive


def point(vertex, affine, origin, previous, source=None):
    values = [(group.group, group.weight) for group in vertex.groups]
    if any(not np.isfinite(weight) or weight < 0 for _, weight in values):
        raise ValueError("Skin edit contains a negative or non-finite weight")
    positive = sorted(((joint, weight) for joint, weight in values if weight > 0),
                      key=lambda item: -item[1])
    if not 1 <= len(positive) <= 4:
        raise ValueError("Skin edit needs one to four positive bone weights per vertex")
    same = origin is not None and sorted(values) == sorted(map(tuple, previous[origin]))
    retained = source is not None and same
    if retained:
        positive = source_values(affine, source)
    matrix, inverse = correction(affine, positive)
    position = np.asarray(vertex.co)
    if not np.isfinite(position).all():
        raise ValueError("Skin edit has a non-finite position")
    padded = list(zip(*source)) if retained else positive + [(0, 0.0)] * (4 - len(positive))
    return {"origin": origin, "inverse": inverse, "translation": matrix[:3, 3],
            "linear": matrix[:3, :3], "rest": affine.get("rest", False),
            "position": position, "joints": [joint for joint, _ in padded],
            "weights": [weight for _, weight in padded],
            "same_weights": same, "source_skin": retained}


def points(obj, record, previous, source=None):
    ids = (vertex_identity.read(obj, record, duplicates=True) if "identity" in record else None)
    if ids is None:
        ids = [None] * len(obj.data.vertices)
    counts = Counter(ids)
    result = []
    for index, vertex in zip(ids, obj.data.vertices):
        origin = index if index is not None and counts[index] == 1 else None
        raw = source[record["vertices"][origin]] if source is not None and origin is not None else None
        result.append(point(vertex, record["affine"], origin, previous, raw))
    return result
