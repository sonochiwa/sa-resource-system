# The glTF add-on options that keep the format's data through Blender 5.2
# (glTF add-on 5.2.40), as measured by the round-trip test of the format.
# Options the installed add-on does not have are skipped.

IMPORT_OPTIONS = {
    "import_pack_images": True,
    "merge_vertices": False,
    "import_shading": "NORMALS",
    "bone_heuristic": "BLENDER",
    "guess_original_bind_pose": True,
    "import_webp_texture": False,
    # Paintjob variant materials have no mesh user. The importer crashes on
    # this option for files without materials, so it is set per file.
    "import_unused_materials": True,
    "import_scene_as_collection": True,
    "import_scene_extras": True,
    "import_select_created_objects": True,
    "import_merge_material_slots": False,
    "export_import_convert_lighting_mode": "SPEC",
}

EXPORT_OPTIONS = {
    "export_format": "GLB",
    "export_extras": True,
    # Custom attributes carry _NIGHT_COLOR.
    "export_attributes": True,
    "export_texcoords": True,
    "export_normals": True,
    "export_tangents": True,
    # ACTIVE writes the active colour attribute as COLOR_0; MATERIAL writes
    # white, and "all" re-exports _NIGHT_COLOR as COLOR_1.
    "export_vertex_color": "ACTIVE",
    "export_all_vertex_colors": False,
    "export_active_vertex_color_when_no_material": True,
    "export_materials": "EXPORT",
    "export_image_format": "AUTO",
    "export_keep_originals": False,
    "export_unused_images": True,
    "export_unused_textures": True,
    "export_cameras": True,
    "export_lights": True,
    "export_import_convert_lighting_mode": "SPEC",
    "export_yup": True,
    "export_apply": False,
    "export_skins": True,
    "export_all_influences": False,
    "export_influence_nb": 4,
    "export_def_bones": False,
    "export_rest_position_armature": True,
    "export_armature_object_remove": False,
    "export_hierarchy_flatten_bones": False,
    "export_leaf_bone": False,
    "export_morph": True,
    "export_morph_normal": True,
    "export_morph_tangent": False,
    "export_morph_animation": True,
    "export_try_sparse_sk": False,
    "export_try_omit_sparse_sk": False,
    "export_animations": True,
    "export_animation_mode": "ACTIONS",
    "export_merge_animation": "ACTION",
    "export_nla_strips": True,
    "export_anim_single_armature": True,
    "export_reset_pose_bones": True,
    "export_frame_range": False,
    # Sampling adds keys and constant channels to every bone.
    "export_force_sampling": False,
    "export_optimize_animation_size": False,
    "export_optimize_animation_keep_anim_armature": True,
    "export_optimize_animation_keep_anim_object": True,
    "export_bake_animation": False,
    "export_anim_slide_to_zero": False,
    "export_negative_frame": "SLIDE",
    "export_pointer_animation": False,
    "export_extra_animations": False,
    "export_gpu_instances": False,
    "export_shared_accessors": False,
    "export_draco_mesh_compression_enable": False,
    "export_meshopt_compression_enable": False,
    "export_use_gltfpack": False,
    "use_selection": False,
    "use_visible": False,
    "use_renderable": False,
    "use_active_collection": False,
    "use_active_scene": False,
    "will_save_settings": False,
}

# The exporter writes KHR_materials_variants (paintjobs) only with this
# add-on preference on.
GLTF_PREFERENCES = {
    "KHR_materials_variants_ui": True,
}


def supported(operator, wanted):
    """The options of `wanted` the installed operator accepts, and the
    names it does not know."""
    known = {}
    for prop in operator.get_rna_type().properties:
        if prop.identifier == "rna_type":
            continue
        items = [i.identifier for i in prop.enum_items] if prop.type == "ENUM" else []
        known[prop.identifier] = items
    used, skipped = {}, []
    for key, value in wanted.items():
        items = known.get(key)
        if items is None or (items and value not in items):
            skipped.append(key)
        else:
            used[key] = value
    return used, skipped
