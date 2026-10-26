# User testing

Resource System remains a 0.x release while users test it with their own
game copies, hardware and mods. A successful validator run and a short game
session do not establish compatibility with every installation.

## Installation and updates

Follow the [installation and upgrade instructions](../README.md#installation)
with the game closed. Preserve your original files and back up the working
installation, settings and saves. Never delete your only converted content.

- On a fresh installation, convert your own originals and run
  `ResourceConverter.exe validate content`. Resolve errors before starting.
- On an update, retain content and mods, including `mods/ids.json`. Run only
  the migration requested in the release notes, from preserved originals.
- Confirm that your selected language, menu, fonts and loaded save still
  work. Keep the mods that a save depends on; missing custom models are not
  repaired by reinstalling the plugin.

## Game sessions

Use a spare save for testing. Record the plugin version, language, game
executable and mod list for each result.

- Start once after the update and again with its generated cache. Load a
  save, move around, close normally and check the next start.
- Play ordinary missions with mission text, cutscenes, interiors, weather
  and effects. Check that menu and mission text use the chosen language.
- Drive, fly and use boats; visit tuning garages and clothing shops. Check
  vehicle parts, ped accessories and CJ body shapes during normal play.
- Save to the spare slot, close the game and load it again with the same
  mods. Check added models and their IDs.
- With your actual folder and ZIP mods, check the intended override wins.
  Test a mod change with the game closed, then confirm its next start.
- Continue longer play sessions on different machines and mod combinations.
  Report visible defects, crashes, hangs and repeatable frame-time spikes.

## Blender sessions

Use copies of projects and the add-on installation steps in the
[modding guide](modding.md). Record the Blender and add-on versions.

- Import and edit assets you actually use: meshes, materials, UV animation,
  vehicle parts, ped skeletons and clothing where applicable.
- Export into a separate mod, validate it against your game content and
  inspect it in-game. Validation does not check every visual result.
- Save and reopen the Blender project. Check that edited game properties,
  references and exported results survive your usual authoring workflow.

## Reporting a problem

Include the following in a repository issue or your test report:

- Resource System and converter versions, executable variant, Windows,
  graphics hardware and driver; Blender/add-on versions for authoring bugs.
- The exact action, location or mission; expected and actual behaviour;
  whether it repeats after restarting and with the same save and mods.
- Relevant mod paths and load order, language, cold or warm cache, and any
  change made immediately before the problem.
- The converter command and complete validation output. A Release plugin
  writes no Resource System log; do not wait for one to appear.
- Screenshots or video and an existing crash report when available. Keep a
  backup of the failing mod/project and save so the case can be reproduced.

Do not upload original game archives, converted Rockstar content or private
files. A small original test asset and exact reproduction steps are enough
when they reproduce the issue. Mark untested checklist items as untested;
do not infer success from unrelated checks.
