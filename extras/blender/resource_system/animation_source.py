"""Keep original animation streams when the imported animation scene is unchanged."""

import base64
import copy
import hashlib
import json

import bpy

from . import glb_file
from . import gtasa_data
from . import animation_channels
from . import animation_timing

SOURCE = "_rs_animation_source"


def properties(owner):
    return {key: gtasa_data.as_plain(value) for key, value in owner.items()}


def snapshot(scene):
    actions = []
    for action in sorted(bpy.data.actions, key=lambda item: item.name):
        curves = []
        for layer in action.layers:
            for strip in layer.strips:
                for bag in strip.channelbags:
                    for curve in bag.fcurves:
                        if curve.modifiers or curve.sampled_points:
                            return None
                        keys = [(list(key.co), list(key.handle_left), list(key.handle_right),
                                 key.interpolation, key.handle_left_type, key.handle_right_type,
                                 key.easing, key.amplitude, key.back, key.period)
                                for key in curve.keyframe_points]
                        curves.append((bag.slot_handle, curve.data_path, curve.array_index,
                                       curve.extrapolation, curve.mute, keys))
        actions.append((action.name, action.use_frame_range, action.frame_start,
                        action.frame_end, curves, properties(action)))
    objects = []
    for obj in sorted(scene.objects, key=lambda item: item.name):
        if obj.constraints or (obj.animation_data and obj.animation_data.drivers):
            return None
        bones = []
        if obj.type == "ARMATURE":
            if any(bone.constraints for bone in obj.pose.bones):
                return None
            bones = [(bone.name, bone.parent.name if bone.parent else None,
                      [list(row) for row in bone.matrix_local],
                      properties(bone), bone.inherit_scale, bone.use_inherit_rotation,
                      bone.use_local_location, bone.use_connect, bone.use_deform,
                      obj.pose.bones[bone.name].rotation_mode)
                     for bone in obj.data.bones]
        animation = obj.animation_data
        if animation and any(strip.use_animated_time or strip.use_animated_influence
                             or strip.modifiers for track in animation.nla_tracks
                             for strip in track.strips):
            return None
        tracks = [] if animation is None else [
            (track.name, track.mute, track.is_solo,
             [(strip.name, strip.action.name if strip.action else None,
               strip.frame_start, strip.frame_end, strip.action_frame_start,
               strip.action_frame_end, strip.scale, strip.repeat, strip.mute,
               strip.blend_type, strip.influence, strip.use_animated_time,
               strip.use_animated_influence, strip.extrapolation, strip.blend_in,
               strip.blend_out, strip.use_auto_blend, strip.use_reverse,
               strip.action_slot_handle)
              for strip in track.strips]) for track in animation.nla_tracks]
        objects.append((obj.name, obj.type, obj.parent.name if obj.parent else None,
                        [list(row) for row in obj.matrix_basis], bones, tracks,
                        gtasa_data.read(obj), obj.rotation_mode))
    return (scene.render.fps, scene.render.fps_base, actions, objects)


def fingerprint(scene):
    state = snapshot(scene)
    if state is None:
        return None
    try:
        encoded = json.dumps(state, sort_keys=True, separators=(",", ":")).encode()
    except TypeError:
        return None
    return hashlib.sha256(encoded).hexdigest()


def clip_fingerprints(scene):
    state = snapshot(scene)
    if state is None:
        return None
    def digest(value):
        return hashlib.sha256(json.dumps(value, sort_keys=True,
                                        separators=(",", ":")).encode()).hexdigest()
    try:
        return {"structure": digest((state[:2], state[3])),
                "actions": {entry[0]: digest(entry) for entry in state[2]},
                "channels": animation_channels.action_states(state[2], state[0] / state[1])}
    except TypeError:
        return None


def note(path, scene, had_actions=False):
    document, binary = glb_file.read(path)
    if not document.get("animations"):
        return True
    if SOURCE in scene or had_actions:
        scene[SOURCE] = ""
        return False
    text = bpy.data.texts.new("Resource System animation source")
    text.from_string(json.dumps({"document": document,
                                 "binary": base64.b64encode(binary).decode(),
                                 "fingerprint": fingerprint(scene),
                                 "clips": clip_fingerprints(scene),
                                 "paths": animation_channels.source_paths(document, scene, binding)}))
    scene[SOURCE] = text.name
    return True


def unchanged(scene):
    text = bpy.data.texts.get(scene.get(SOURCE, ""))
    if text is None:
        return None
    saved = json.loads(text.as_string())
    current = fingerprint(scene)
    return saved if current is not None and current == saved["fingerprint"] else None


def binding(node):
    data = node.get("extras", {}).get("gtasa", {})
    return ("bone", data["boneId"]) if "boneId" in data else ("name", node.get("name", ""))


def retained(scene):
    saved = unchanged(scene)
    if saved is not None:
        return saved
    text = bpy.data.texts.get(scene.get(SOURCE, ""))
    if text is None:
        return None
    saved = json.loads(text.as_string())
    before, current = saved.get("clips"), clip_fingerprints(scene)
    if before is None or current is None:
        return None
    # Curves may change independently; rig, timing and NLA changes can
    # affect every clip and therefore disable partial retention.
    if before["structure"] != current["structure"]:
        return None
    names = {name for name, digest in before["actions"].items()
             if current["actions"].get(name) == digest}
    clips = [clip for clip in saved["document"]["animations"] if clip.get("name") in names]
    channel_clips = []
    for clip in saved["document"]["animations"]:
        name = clip.get("name")
        if name in names:
            continue
        paths = saved.get("paths", {}).get(name)
        if paths is None:
            continue
        selected = animation_channels.selected(clip, paths,
                    before.get("channels", {}).get(name), current["channels"].get(name))
        if selected is not None:
            clips.append(selected)
            channel_clips.append(name)
    if not clips:
        return None
    saved["document"]["animations"] = clips
    saved["partial"] = True
    saved["channel_clips"] = channel_clips
    return saved


def merge(document, binary, source, source_binary, partial=False, channel_clips=()):
    targets = {}
    for index, node in enumerate(document.get("nodes", [])):
        targets.setdefault(binding(node), []).append(index)
    animations = copy.deepcopy(source["animations"])
    accessors = {}
    views = {}
    offset = (len(binary) + 3) & ~3
    binary += b"\0" * (offset - len(binary)) + source_binary
    for animation in animations:
        for channel in animation["channels"]:
            target = channel["target"]
            matches = targets.get(binding(source["nodes"][target["node"]]), [])
            if len(matches) != 1:
                raise ValueError("Animation source has no unique exported node binding")
            target["node"] = matches[0]
        for sampler in animation["samplers"]:
            for key in ("input", "output"):
                index = sampler[key]
                if index not in accessors:
                    accessor = copy.deepcopy(source["accessors"][index])
                    if "sparse" in accessor or "bufferView" not in accessor:
                        raise ValueError("Animation source requires a dense accessor")
                    view_index = accessor["bufferView"]
                    if view_index not in views:
                        view = copy.deepcopy(source["bufferViews"][view_index])
                        if view.get("buffer", 0) != 0:
                            raise ValueError("Animation source requires its embedded buffer")
                        view["buffer"] = 0
                        view["byteOffset"] = view.get("byteOffset", 0) + offset
                        views[view_index] = len(document.setdefault("bufferViews", []))
                        document["bufferViews"].append(view)
                    accessor["bufferView"] = views[view_index]
                    accessors[index] = len(document.setdefault("accessors", []))
                    document["accessors"].append(accessor)
                sampler[key] = accessors[index]
    if partial:
        replacements = {clip["name"]: clip for clip in animations}
        for clip in document.get("animations", []):
            name = clip.get("name")
            if name in channel_clips and name in replacements:
                binary = animation_timing.apply(document, binary, clip, replacements[name])
                replacements[name] = animation_channels.combine(clip, replacements[name])
        exported = document.get("animations", [])
        names = [clip.get("name") for clip in exported]
        if len(names) != len(set(names)):
            raise ValueError("Animation export has ambiguous clip names")
        document["animations"] = [replacements.pop(clip.get("name"), clip)
                                  for clip in exported]
        document["animations"].extend(replacements.values())
    else:
        document["animations"] = animations
    document["buffers"] = [{"byteLength": len(binary)}]
    return document, binary


def restore(path, saved):
    document, binary = glb_file.read(path)
    if saved is not None:
        document, binary = merge(document, binary, saved["document"],
                                 base64.b64decode(saved["binary"], validate=True),
                                 saved.get("partial", False), saved.get("channel_clips", ()))
    for scene in document.get("scenes", []):
        scene.get("extras", {}).pop(SOURCE, None)
    glb_file.write(path, document, binary)
