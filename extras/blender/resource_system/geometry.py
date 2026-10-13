import math


def bake(mesh, matrix):
    if any(not math.isfinite(value) for row in matrix for value in row):
        raise ValueError("Geometry transforms must be finite")
    try:
        normal_matrix = matrix.inverted().transposed().to_3x3()
    except ValueError as error:
        raise ValueError("Geometry transforms must be invertible") from error
    normals = [item.vector.copy() for item in mesh.corner_normals]
    name = "_rs_bake_corner"
    while mesh.attributes.get(name):
        name += "_"
    marker = mesh.attributes.new(name, "INT", "CORNER")
    for index, item in enumerate(marker.data):
        item.value = index
    try:
        mesh.transform(matrix)
        if matrix.determinant() < 0:
            mesh.flip_normals()
        values = [(normal_matrix @ normals[item.value]).normalized() for item in marker.data]
        if any(not math.isfinite(value) for normal in values for value in normal):
            raise ValueError("Baked normals must be finite")
        mesh.normals_split_custom_set(values)
        mesh.update()
    finally:
        mesh.attributes.remove(marker)
