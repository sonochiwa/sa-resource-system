"""Preserve preferences and an edited project through an isolated ZIP upgrade."""

import hashlib
import importlib
import json
import os
import subprocess
import tomllib
from pathlib import Path

import bpy

ROOT = Path(__file__).resolve().parents[1]
MODULE = os.environ["RS_TEST_ADDON_MODULE"]
OUT = Path(os.environ["RS_TEST_UPGRADE_DIRECTORY"]).resolve()
addon = importlib.import_module(MODULE)
assert Path(addon.__file__).resolve().parent == Path(os.environ["RS_TEST_ADDON_DIRECTORY"])
assert MODULE in bpy.context.preferences.addons, "The installed extension is not enabled"
preferences = bpy.context.preferences.addons[MODULE].preferences
version = tuple(map(int, tomllib.loads((Path(addon.__file__).parent /
                                      "blender_manifest.toml").read_text())["version"].split(".")))
project = OUT / "edited.blend"
baseline = OUT / "before" / "objects" / "rs_example_box.glb"
exported = OUT / "after" / "objects" / "rs_example_box.glb"


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def export(path):
    path.parent.mkdir(parents=True, exist_ok=True)
    assert bpy.ops.export_scene.gtasa_glb(filepath=str(path), validate=False) == {"FINISHED"}


def seed():
    OUT.mkdir(exist_ok=False)
    preferences.converter_path = str(ROOT / "build" / "ResourceConverter.exe")
    preferences.game_directory = str(OUT / "empty-base")
    Path(preferences.game_directory).mkdir()
    assert bpy.ops.wm.save_userpref() == {"FINISHED"}
    previous = bpy.context.scene
    bpy.context.window.scene = bpy.data.scenes.new("Artist project before upgrade")
    bpy.data.scenes.remove(previous)
    sample = ROOT / "extras/examples/box/objects/rs_example_box.glb"
    assert bpy.ops.import_scene.gtasa_glb(filepath=str(sample)) == {"FINISHED"}
    body = next(obj for obj in bpy.context.scene.objects if obj.type == "MESH")
    body.data.vertices[0].co.x += 0.125
    body.data.update()
    shader = body.data.materials[0].node_tree.nodes.get("Principled BSDF")
    shader.inputs["Base Color"].default_value = (0.21, 0.42, 0.63, 1.0)
    bpy.context.scene["artist_note"] = "Keep my edits across the extension upgrade"
    bpy.context.window_manager.gtasa_category = "objects"
    export(baseline)
    assert bpy.ops.wm.save_as_mainfile(filepath=str(project)) == {"FINISHED"}
    state = {"from_version": list(version), "project_sha256": sha(project),
             "converter": preferences.converter_path, "game": preferences.game_directory,
             "baseline_sha256": sha(baseline), "sample_sha256": sha(sample),
             "vertex": list(body.data.vertices[0].co)}
    (OUT / "seed.json").write_text(json.dumps(state, indent=2), encoding="utf-8")


def check():
    state = json.loads((OUT / "seed.json").read_text(encoding="utf-8"))
    assert ".".join(map(str, version)) == os.environ["RS_TEST_UPGRADE_VERSION"]
    assert preferences.converter_path == state["converter"]
    assert preferences.game_directory == state["game"]
    assert sha(project) == state["project_sha256"]
    assert bpy.ops.wm.open_mainfile(filepath=str(project)) == {"FINISHED"}
    assert bpy.context.scene["artist_note"] == "Keep my edits across the extension upgrade"
    body = next(obj for obj in bpy.context.scene.objects if obj.type == "MESH")
    assert list(body.data.vertices[0].co) == state["vertex"]
    color = body.data.materials[0].node_tree.nodes.get("Principled BSDF").inputs["Base Color"]
    assert all(abs(a - b) < 1e-6 for a, b in zip(color.default_value, (0.21, 0.42, 0.63, 1)))
    bpy.context.window_manager.gtasa_category = "objects"
    export(exported)
    assert exported.read_bytes() == baseline.read_bytes(), "Upgraded project export differs"
    for name, path in (("before", baseline), ("after", exported)):
        result = subprocess.run([state["converter"], "validate", str(path)],
                                capture_output=True, text=True)
        (OUT / (name + "-validate.log")).write_text(result.stdout + result.stderr,
                                                  encoding="utf-8")
        assert result.returncode == 0, result.stdout + result.stderr
    assert sha(project) == state["project_sha256"]
    assert sha(ROOT / "extras/examples/box/objects/rs_example_box.glb") == state["sample_sha256"]
    proof = {"from_version": state["from_version"], "to_version": list(version),
             "preferences_preserved": True, "enabled_after_restart": True,
             "project_preserved": True, "edited_export_byte_exact": True,
             "converter_validate_before_after": True, "export_sha256": sha(exported)}
    (OUT / "proof.json").write_text(json.dumps(proof, indent=2), encoding="utf-8")


if __name__ == "__main__":
    {"seed": seed, "check": check}[os.environ["RS_TEST_UPGRADE_PHASE"]]()
