"""Keep decoded linear colours before Blender quantizes them to bytes."""

from contextlib import contextmanager

import numpy as np


def values(gltf, source, semantic, domain):
    from io_scene_gltf2.blender.imp.mesh import BinaryData, points_edges_tris

    chunks = []
    for primitive in source.primitives:
        if 'POSITION' not in primitive.attributes:
            continue
        if primitive.indices is None:
            count = gltf.data.accessors[primitive.attributes['POSITION']].count
            indices = np.arange(count, dtype=np.uint32)
        else:
            indices = BinaryData.decode_accessor(gltf, primitive.indices,
                                                 cache=True).reshape(-1)
        mode = 4 if primitive.mode is None else primitive.mode
        streams = points_edges_tris(mode, indices)
        indices = next(stream for stream in streams if stream is not None)
        if domain == 'POINT':
            indices = np.unique(indices)
        if semantic in primitive.attributes:
            colours = BinaryData.decode_accessor(
                gltf, primitive.attributes[semantic], cache=True)[indices]
            if colours.shape[1] == 3:
                colours = np.column_stack((colours, np.ones(len(colours))))
        else:
            colours = np.ones((len(indices), 4), dtype=np.float32)
        chunks.append(colours)
    return np.concatenate(chunks).astype(np.float32)


def restore(gltf, source, mesh):
    layers = mesh.color_attributes
    active = layers.active_color.name if layers.active_color else None
    rendered = (layers[layers.render_color_index].name
                if len(layers) else None)
    pending = []
    for index in range(len(layers)):
        name = 'Color' if index == 0 else 'Color.%03d' % index
        layer = layers.get(name)
        if layer is None or layer.data_type != 'BYTE_COLOR':
            break
        colours = values(gltf, source, 'COLOR_%d' % index, layer.domain)
        if len(colours) != len(layer.data):
            raise ValueError('Imported vertex colours do not match source layout')
        pending.append((name, layer.domain, colours))
    for name, domain, colours in pending:
        layers.remove(layers[name])
        layer = layers.new(name=name, type='FLOAT_COLOR', domain=domain)
        layer.data.foreach_set('color', colours.reshape(-1))
    names = [layer.name for layer in layers]
    if active in names:
        layers.active_color_index = names.index(active)
    if rendered in names:
        layers.render_color_index = names.index(rendered)


@contextmanager
def captured():
    from io_scene_gltf2.blender.imp import mesh as importer

    original = importer.create_mesh

    def create(gltf, index, skin):
        mesh = original(gltf, index, skin)
        try:
            restore(gltf, gltf.data.meshes[index], mesh)
        finally:
            gltf.decode_accessor_cache = {}
        return mesh

    importer.create_mesh = create
    try:
        yield
    finally:
        importer.create_mesh = original
