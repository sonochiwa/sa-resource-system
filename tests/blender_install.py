"""Build, install and test the extension ZIP in an isolated Blender profile."""

import argparse
import ast
import hashlib
import json
import os
import re
import subprocess
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SUITES = ("blender_ped_parts.py", "blender_clothing.py", "blender_export.py",
          "blender_game_view.py",
          "blender_templates.py", "blender_weight_transfer.py",
          "blender_vehicle_authoring.py", "blender_vehicle_members.py",
          "blender_asset_prepare.py", "blender_wheel_sets.py", "blender_texture_settings.py",
          "blender_extra_rules.py", "blender_uv_editor.py", "blender_mesh_indices.py",
          "blender_placements.py", "blender_geometry_preparation.py", "blender_vehicle_wheel.py",
          "blender_animation_source.py", "blender_clump_source.py", "blender_vehicle_identity.py",
          "blender_rigid_positions.py",
          "blender_clump_positions.py", "blender_topology.py", "blender_skin_rebuild.py",
          "blender_geometry_storage.py", "blender_rest_guard.py", "blender_rest_edit.py",
          "blender_normal_fans.py", "blender_clump_uv.py",
          "blender_import_colours.py", "blender_clump_colours.py", "blender_editor_coverage.py")


def checked_test_count(log, suite):
    if "INSTALLED ADDON CHECKED:" not in log:
        raise RuntimeError("Installed module path was not verified: " + suite)
    summaries = re.findall(r"^Ran (\d+) tests? in .+$", log, re.M)
    if len(summaries) != 1 or int(summaries[0]) == 0:
        raise RuntimeError("No unique nonempty test result: " + suite)
    if not re.search(r"^Ran \d+ tests? in [^\n]+\n\nOK(?:\n|$)", log, re.M):
        raise RuntimeError("Test suite did not report success: " + suite)
    return int(summaries[0])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--blender", required=True, help="Blender executable")
    parser.add_argument("--out", required=True, help="fresh test output directory")
    parser.add_argument("--upgrade-from", help="previous extension ZIP to upgrade in isolation")
    options = parser.parse_args()
    out = Path(options.out).resolve()
    out.mkdir(parents=True, exist_ok=True)
    if (out / "config").exists() or (out / "repository").exists():
        raise RuntimeError("Use a fresh output directory; existing profiles are not overwritten")
    source = ROOT / "extras" / "blender" / "resource_system"
    version = re.search(r'^version\s*=\s*"([^"]+)"',
                        (source / "blender_manifest.toml").read_text(encoding="utf-8"), re.M).group(1)
    assignments = ast.parse((source / "__init__.py").read_text(encoding="utf-8")).body
    info = next(ast.literal_eval(node.value) for node in assignments if isinstance(node, ast.Assign)
                and any(isinstance(target, ast.Name) and target.id == "bl_info" for target in node.targets))
    if info["version"] != tuple(map(int, version.split("."))):
        raise RuntimeError("Add-on versions do not agree")
    env = os.environ.copy()
    temporary = out / "temp"
    temporary.mkdir(parents=True, exist_ok=True)
    env["TEMP"] = env["TMP"] = str(temporary.resolve())
    env["PYTHONDONTWRITEBYTECODE"] = "1"
    for key, folder in (("BLENDER_USER_CONFIG", "config"), ("BLENDER_USER_SCRIPTS", "scripts"),
                        ("BLENDER_USER_EXTENSIONS", "extensions")):
        directory = out / folder
        directory.mkdir()
        env[key] = str(directory)
    archive = out / "resource-system-blender.zip"

    def run(label, arguments):
        with (out / (label + ".log")).open("w", encoding="utf-8") as log:
            result = subprocess.run([options.blender, "-b", *arguments], env=env,
                                    stdout=log, stderr=subprocess.STDOUT)
        if result.returncode:
            raise RuntimeError(label + " failed; see " + str(out / (label + ".log")))
        print(label + " passed", flush=True)

    isolation = (
        "import bpy, os; from pathlib import Path; "
        "pairs=[('CONFIG','BLENDER_USER_CONFIG'),('SCRIPTS','BLENDER_USER_SCRIPTS'),"
        "('EXTENSIONS','BLENDER_USER_EXTENSIONS')]; "
        "assert all(Path(bpy.utils.user_resource(kind)).resolve()==Path(os.environ[key]).resolve() "
        "for kind,key in pairs), 'Blender ignored a profile override'; print('PROFILE ISOLATION VERIFIED')")
    run("isolation", ["--factory-startup", "--python-exit-code", "1", "--python-expr", isolation])
    run("build", ["--factory-startup", "--command", "extension", "build",
                  "--source-dir", str(source), "--output-filepath", str(archive)])
    run("validate", ["--factory-startup", "--command", "extension", "validate", str(archive)])
    with zipfile.ZipFile(archive) as package:
        entries = sorted(package.namelist())
        expected = {path.name for path in source.iterdir() if path.is_file()
                    and (path.suffix in (".py", ".json", ".toml") or path.name == "LICENSE")}
        if set(entries) != expected:
            raise RuntimeError("Unexpected ZIP contents: " + repr(entries))
        if package.read("LICENSE") != (ROOT / "LICENSE").read_bytes():
            raise RuntimeError("Packaged license does not match the repository")
    repository = out / "repository"
    run("repo-add", ["--command", "extension", "repo-add", "rs_test",
                     "--directory", str(repository)])
    previous = Path(options.upgrade_from).resolve() if options.upgrade_from else archive
    run("install", ["--command", "extension", "install-file", "--repo", "rs_test",
                    "--enable", str(previous)])
    installed = repository / "resource_system"
    env["RS_TEST_ADDON_MODULE"] = "bl_ext.rs_test.resource_system"
    env["RS_TEST_ADDON_DIRECTORY"] = str(installed)
    env["RS_TEST_UPGRADE_DIRECTORY"] = str(out / "upgrade")
    env["RS_TEST_UPGRADE_VERSION"] = version
    upgrade_script = str(ROOT / "tests" / "blender_upgrade.py")
    env["RS_TEST_UPGRADE_PHASE"] = "seed"
    run("upgrade-seed", ["--python-exit-code", "1", "--python", upgrade_script])
    run("upgrade-install", ["--command", "extension", "install-file", "--repo", "rs_test",
                            "--enable", str(archive)])
    env["RS_TEST_UPGRADE_PHASE"] = "check"
    run("upgrade-check", ["--python-exit-code", "1", "--python", upgrade_script])
    upgrade = json.loads((out / "upgrade" / "proof.json").read_text(encoding="utf-8"))
    upgrade["previous_archive_sha256"] = hashlib.sha256(previous.read_bytes()).hexdigest()
    del env["RS_TEST_UPGRADE_PHASE"]
    installed_entries = {path.name for path in installed.iterdir() if path.is_file()
                         and (path.suffix in (".py", ".json", ".toml") or path.name == "LICENSE")}
    if installed_entries != expected:
        raise RuntimeError("Upgraded installation has missing or stale source files")
    for name in expected:
        if (installed / name).read_bytes() != (source / name).read_bytes():
            raise RuntimeError("Installed file mismatch: " + name)
    suites = SUITES
    counts = {}
    for name in suites:
        run(name, ["--python-exit-code", "1", "--python", str(ROOT / "tests" / name)])
        counts[name] = checked_test_count((out / (name + ".log")).read_text(encoding="utf-8"), name)
    proof = {"archive": str(archive), "version": version,
             "sha256": hashlib.sha256(archive.read_bytes()).hexdigest(),
             "entries": entries, "installed_module": env["RS_TEST_ADDON_MODULE"],
             "installed_directory": str(installed), "suites": list(suites),
             "test_counts": counts, "tests_run": sum(counts.values()),
             "upgrade": upgrade, "all_passed": True}
    (out / "proof.json").write_text(json.dumps(proof, indent=2), encoding="utf-8")


if __name__ == "__main__":
    main()
