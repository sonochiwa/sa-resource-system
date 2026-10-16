# Original object example

`box/objects/rs_example_box.glb` is an original 1 x 1 x 1.5 m box with two
material colours and matching box collision. It has no textures, game-file
dependencies or requested model ID. It is covered by the repository's
[MIT license](../../LICENSE).

1. Enable the Resource System Blender add-on and import the GLB through
   **File > Import > GTA SA Resource System (.glb)** into an empty resource
   scene.
2. Edit the geometry, materials or collision and export under
   `objects/rs_example_box.glb` in your own mod folder.
3. Run `ResourceConverter validate <mod-folder>` to check the exported mod.
4. To see the box in game, add an IPL placement with an unused requested ID
   as described in the [modding guide](../../docs/modding.md).

The `box` folder is already a mod folder that can be copied into `mods`.
Its model receives a stable ID when the game registers it.

`create_box.py` regenerates the example without reading game assets. Open
it in Blender's Text Editor with the add-on enabled, switch to Object Mode
and run it. It creates a separate resource scene and replaces the bundled
example GLB beside the script. Existing scenes stay available.
