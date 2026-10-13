def materials(obj):
    result = {slot.material for slot in obj.material_slots if slot.material}
    result.update(variant.material for variant in
                  getattr(obj.data, "gltf2_variant_mesh_data", ()) if variant.material)
    return result


def images(material):
    result, visited = set(), set()
    pending = [material.node_tree] if material.use_nodes and material.node_tree else []
    while pending:
        tree = pending.pop()
        if tree in visited:
            continue
        visited.add(tree)
        for node in tree.nodes:
            image = getattr(node, "image", None)
            if image:
                result.add(image)
            group = getattr(node, "node_tree", None)
            if group:
                pending.append(group)
    return result


def users(objects, datablock):
    return [obj for obj in objects if obj == datablock or obj.data == datablock
            or datablock in materials(obj)]
