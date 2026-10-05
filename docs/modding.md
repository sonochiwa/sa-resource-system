# Resource System Modding Guide

A walk through the common tasks. The rules behind each step, and every key
and value, are in the [format specification](format.md).

## What changes for modders

GTA San Andreas keeps its models in DFF, textures in TXD, animations in IFP
and collision in COL files packed into IMG archives, with IDE lines and data
files holding everything else. With Resource System the game reads:

- one glTF binary file (`.glb`) per model, holding meshes, textures,
  collision and 2D effects;
- one `asset.json` per model instead of its IDE, handling and carcols lines;
- plain folders instead of IMG archives, so a mod is a folder, or a zip,
  that mirrors the converted content and replaces whole assets.

You edit models in Blender or any glTF editor, edit `asset.json` in a text
editor, and check the result with `ResourceConverter validate` before you
start the game.

After the conversion the game reads none of its IMG archives or its DFF,
TXD, IFP, COL, IDE and IPL files; everything comes from `content/base` and
the mods.

## Folder layout

```text
<game>/
  gta_sa.exe
  ResourceConverter.exe
  scripts/ResourceSystem.asi
  content/base/            converted content; never edit it
    vehicles/infernus/
      asset.json
      infernus.glb
    peds/male01/
    anims/ped/
    ui/hud/                PNG files and asset.json
    textures/shared/vehicle/
  mods/
    load-order.json        optional
    ids.json               written by the game: IDs of new models; keep it
    my-infernus/           a folder mod
    new-cars.zip           a zip mod
  cache/                   rebuilt when deleted; delete it with the game closed
```

A mod has the same folders as `content/base`. An asset is a folder with an
`asset.json`; its logical path is the folder path inside the mod, for
example `vehicles/infernus`. The last segment is the model name the game
uses:

- at most 23 characters (animation libraries: 15);
- no spaces, since the game splits its IDE lines at spaces (folders above
  it may hold them);
- no commas and none of `< > : " | ? *` in any folder name, and no folder
  name ending in a space or a dot (format section 2.2);
- unique across all mods and the base content, ignoring case.

The model file is `<model name>.glb` next to `asset.json`, or the file
`asset.json` names in `model`. PNG files next to the glb are extra textures
of the model's dictionary (icons, textures no material uses); their
settings go in `asset.json` `textures`, whose order is the order they join
the dictionary in.

## Mods, zips and load order

- Every folder and every `.zip` in `mods/` is a mod.
- A zip whose root holds exactly one folder and no files uses that folder as
  the mod root, so both `my-mod.zip/vehicles/...` and
  `my-mod.zip/my-mod/vehicles/...` work. Zips are extracted into
  `cache/mods/` and extracted again when the zip changes.
- A folder and a zip with the same name are both ignored.
- Without `load-order.json` mods load in alphabetical order, and a later mod
  wins. With it, the listed mods load first, lowest priority first, and
  unlisted mods load after them alphabetically:

  ```json
  {"order": ["base-fixes", "my-infernus", "new-cars.zip"]}
  ```

- An asset is replaced whole: when a mod has `vehicles/infernus/asset.json`,
  no file of `vehicles/infernus/` from a lower layer is used. Manifests and
  models are never merged.
- A mod asset the game cannot use falls back to the same path in the next
  lower layer, and finally to the base content. An asset that no layer can
  build is not loaded.

## Replace a car

1. Create `mods/my-infernus/vehicles/infernus/`.
2. Copy `content/base/vehicles/infernus/asset.json` into it.
3. In Blender, import `content/base/vehicles/infernus/infernus.glb` with
   **File > Import > GTA SA Resource System (.glb)**.
4. Edit the model. Keep the `gtasa` data of the nodes and materials.
5. Export with **File > Export > GTA SA Resource System (.glb)** to
   `mods/my-infernus/vehicles/infernus/infernus.glb`.
6. Run `ResourceConverter validate mods\my-infernus`. The add-on runs it
   after each export when the converter path is set.

The replacement keeps the vanilla model ID (411), so scripts, map files and
servers still spawn it. `legacyId` in a replacing manifest may only repeat
that ID.

Shared vehicle textures (`vehiclegeneric256`, lights, plates) stay in
`content/base/textures/shared/vehicle/`; the glb names them by a relative
`uri` such as `../../textures/shared/vehicle/vehiclegeneric256.png`, which
resolves through all layers. The add-on keeps these references when you do
not change the image; an image you paint over is embedded in the glb and
belongs to your model only.

Converted textures also carry the vanilla compressed texture as a DDS next
to their PNG, inside the glb or as a `.dds` file. The game uses the DDS
only while the PNG is the one it was made from, so the vanilla texels stay
exact and an edited PNG always shows your edit. The add-on keeps the DDS of
every image you do not change.

## Add a new car

1. Create `mods/new-cars/vehicles/mycar/` with `mycar.glb` and
   `asset.json`.
2. Leave out `legacyId`, so the game gives the car a free ID and records it
   in `mods/ids.json`:

   ```json
   {
     "formatVersion": 1,
     "type": "vehicle",
     "basedOn": "vehicles/infernus",
     "vehicleType": "automobile",
     "gameName": "MYCAR",
     "vehicleClass": "executive",
     "frequency": 0,
     "colors": [[12, 1], [64, 1]],
     "handling": {}
   }
   ```

3. `basedOn` names the vehicle whose behaviour the new car copies wherever
   the game decides by model ID: engine sounds, sirens and police
   behaviour, aircraft weapons, boat buoyancy, towing, kill counters.
4. The new car starts from the handling line of its `basedOn` vehicle (or
   the line `handling.legacyName` names). To change a value, write the
   whole group in `handling`: every car key, or the complete `bike`,
   `flying` or `boat` object. A partial group is an error, and so is a car
   with neither `basedOn` nor `legacyName`, or one whose line is not a
   line a vehicle of `content/base` names. The game has room for 46
   vehicles with handling of their own; validate reports any beyond that.
5. The car's ID is in `mods/ids.json` once the game has started with the
   mod. Keep that file: the car keeps its ID while the mod path exists.

Vehicle glb rules the validator checks:

- one node with role `root`;
- every role must exist in the class table of `vehicleType` (a `door` with
  side `lr` exists on an automobile, not on a bike);
- automobiles, monster trucks, quads and trailers need a `chassis`, wheels
  `lf`, `lr`, `rf`, `rr`, and a mesh on the main wheel `rf` (the game copies
  it to every wheel); bikes need wheels `front` and `rear`;
- at most 6 extras and 4 paintjobs (material variants);
- collision spheres, boxes or a collision mesh;
- frame names of at most 23 characters; a node without a role whose name
  holds `_ok`, `_dam` or `_vlo` needs the `state` and `lod` the game reads
  from them (format section 5.4).

## Add a tuning part

A tuning part is an `upgrade` asset. Start from a vanilla part of the same
kind, for example `content/base/vehicles/upgrades/spl_a_l_b/` (the Elegy's
spoiler):

1. Create `mods/my-parts/vehicles/upgrades/my_spoiler/` with
   `my_spoiler.glb` and `asset.json`. Leave out `legacyId`; the part gets a
   free ID like any new model.
2. Model the part around its origin, which the game puts on the vehicle's
   mount for the slot (`ug_spoiler` for a spoiler). Meshes with
   `state: damaged` are its damaged look, with the `damageable` flag.
   Shared vehicle textures are named by `uri` as on a car; `plate: true`
   marks a number plate surface.
3. Say where it goes, which vehicles take it and what the garages ask:

   ```json
   {
     "formatVersion": 1,
     "type": "upgrade",
     "textureDictionary": "vehicle",
     "drawDistance": 100,
     "slot": "spoiler",
     "vehicles": ["vehicles/elegy", "vehicles/sultan"],
     "shop": {
       "price": 1500,
       "garages": ["wheelArchAngels"],
       "name": "Carbon Wing"
     }
   }
   ```

4. Run validate and start the game. Wheel Arch Angels now offers the
   spoiler for the Elegy and the Sultan in its spoiler menu.

- Mounted parts need the vehicle's mount: a spoiler fits only a car whose
  glb has an `upgradeMount` node with `upgradeSlot: spoiler`.
- Wheels use `"slot": "wheel"` and `"wheelSets": [{"set": 1}]` instead of
  `vehicles`: every vehicle whose `wheels.upgradeClass` is 1 is offered
  them. Set 3 is empty in the vanilla game; a mod can fill it and give its
  cars `upgradeClass` 3.
- A pair fitted together, such as left and right side skirts, names its
  partner in `linkedUpgrade`.
- `garages` takes `transfender`, `locoLowCo` and `wheelArchAngels`. Without
  `shop` the part is not sold; scripts and plugins can still fit it.
- A new car lists the parts it takes in its own `upgrades`, vanilla or new.
  To give an existing part to another existing car, replace the part's
  asset (copy its folder) and add the car to `vehicles`.
- A car takes 16 parts besides hydraulics and stereo, and a wheel set holds
  15 wheels; validate reports parts past these limits. A part listed twice
  in `upgrades` is taken, and counted, twice.
- Garage cars keep their parts through saves. Keep `mods/ids.json`: it keeps
  the part's ID. When a part's mod is removed, cars come out of the garage
  without it.

## Add a map object

A new world object is an `object` asset, placed by an IPL file of the mod:

1. Create `mods/my-map/objects/my-map/my_crate/` with `my_crate.glb` and
   `asset.json`. Give the glb collision nodes (boxes, spheres or a
   collision mesh, format section 11); without them the player walks
   through the object.
2. IPL lines give model IDs, so request a free ID in `legacyId`; validate
   reports an ID that is taken:

   ```json
   {
     "formatVersion": 1,
     "type": "object",
     "legacyId": 19000,
     "drawDistance": 150
   }
   ```

3. Place it in `mods/my-map/maps/my-map/my-map.ipl`, in the game's text
   format (ID, model, interior, position, rotation quaternion, LOD):

   ```text
   inst
   19000, my_crate, 0, 2498.0, -1672.0, 14.1, 0, 0, 0, 1, -1
   end
   ```

4. Copy `content/base/maps/gta.dat` to `mods/my-map/maps/gta.dat` and add a
   line `IPL maps/my-map/my-map.ipl` at its end.
5. Run validate and start the game.

The game streams the collision of new objects by the area their placements
cover, one collision slot per asset folder, so keep one map area per
folder. Two mods that both change `maps/gta.dat` replace each other's copy;
merge their `IPL` lines into one mod.

World object names hold at most 21 characters, the most a collision entry
stores. The game tests a large collision mesh in groups of neighbouring
faces taken from the face list, so keep faces that lie together together
in the mesh. A converted collision mesh may carry `faceOrder`, the vanilla
face order; delete it from the collision section after editing the mesh
(format section 11).

## Retexture the UI

The HUD, fonts, menus, radar tiles, particles and loading screens are
folders of PNG files:

1. Copy the whole folder, for example `content/base/ui/hud/`, to
   `mods/my-hud/ui/hud/`, including its `asset.json`.
2. Edit the PNG files. The file name without `.png` is the texture name, at
   most 31 characters. Keep alpha channels where the original has them. A
   `.dds` of the same name is the vanilla compressed texture; the game uses
   it only while its PNG is unchanged, so delete the DDS of a PNG you edit.
3. Keep `legacyTxd` in `asset.json`: it names the stock dictionary the
   folder replaces (`models/hud.txd`, `models/gta3.img/radar00.txd`).

The folder replaces the base folder whole: a texture you leave out is
missing. Folders are found only as `ui/<name>`, `ui/<group>/<name>` and
`textures/<name>`. `defaults` and `textures` in `asset.json` set filtering,
wrapping, mipmaps and compression, which a PNG cannot store.

## Paintjobs, lights and plates

Vehicle behaviour that the stock game tied to magic colours and texture
names is explicit data on the material (`gtasa` custom property):

| Key | Meaning |
| --- | --- |
| `paint` | Paint slot `primary` .. `quaternary`; the colour comes from `colors` |
| `light` | Lamp lens `headlightLeft`, `headlightRight`, `tailLightLeft`, `tailLightRight` |
| `plate`, `plateBack` | Number plate text and background |
| `remap` | Paintjob placeholder; each glTF material variant is one paintjob |
| `dirt` | Dirt texture (visible with SilentPatch's dirt fix) |
| `envMap` | Reflection: `mode` `wave` or `camera`, optional `texture` |

## Install the Blender add-on

1. Copy [`extras/blender/resource_system`](../extras/blender/resource_system)
   into Blender's add-on folder,
   `%APPDATA%\Blender Foundation\Blender\5.2\scripts\addons\`.
2. In **Edit > Preferences > Add-ons**, enable **GTA SA Resource System**.
3. In its preferences set **ResourceConverter.exe** and the **Game
   directory** (the folder with `content\base`). Every export is then
   validated.

The add-on needs Blender 5.2 or later.

## Import and export

Use **File > Import > GTA SA Resource System (.glb)** and **File > Export >
GTA SA Resource System (.glb)**, not the plain glTF entries. They set the
glTF options that keep the format's data: custom properties, vertex colour
and custom attributes, lights, tangents, skins, material variants and one
animation per action. After export the add-on restores what Blender
changes: textures that came from a shared file and were not edited are
referenced by their `uri` again, the texture each image is first used by
gets back its original filter, every texture whose image you did not change
gets its DDS back, and 32-bit values Blender can only hold as negative
numbers (skin matrix words) are written back as stored. On import, a face
that uses the same vertices as another face (the back of a double-sided
surface) gets copies of them, since Blender keeps one face per set of
vertices.

## The GTA SA sidebar

Press **N** in the 3D viewport and open the **GTA SA** tab:

- **Node**: the `gtasa` data of the active object: role, side, index,
  state, lod, dummy, upgrade mount, bone ID, and the collision, corona and
  effect sections. Each value offers the allowed values; the panel adds the
  keys a choice requires and hides the ones it forbids. **Add GTA SA data**
  creates an empty `gtasa` to fill in.
- **Mesh**: `normals`, `lit` and `pipeline` of the active mesh.
- **Material**: paint, light, plate, remap, dirt, reflection, specular,
  texture hints, collision surface.
- **Export and Check**: import, export, **Check Scene** and **Validate
  File**.

The same values are scriptable:

```python
wm = bpy.context.window_manager
wm.gtasa_object.role = "door"
wm.gtasa_object.side = "rr"
wm.gtasa_material.paint = "primary"
```

## Check Scene

Before each export the add-on looks for data Blender or the exporter would
lose:

- faces that reuse another face's vertices (the plain glTF importer drops
  them; the add-on's import keeps them);
- 8-bit colour attributes (Byte Color), which lose precision; convert them
  to Color (float);
- `_NIGHT_COLOR` as the active colour attribute (the day colours would be
  exported from it);
- more than eight UV maps, shape keys, modifiers other than Armature, more
  than 4 bone weights per vertex;
- a missing or duplicate `root`, values outside the allowed lists, unknown
  keys, frame names over 23 and texture names over 31 characters.

## Validate

```powershell
.\ResourceConverter.exe validate mods\my-infernus
.\ResourceConverter.exe validate mods\new-cars.zip
.\ResourceConverter.exe validate mods\my-infernus\vehicles\infernus
.\ResourceConverter.exe validate mods\my-infernus\vehicles\infernus\infernus.glb
.\ResourceConverter.exe validate .
```

The last form, run in the game directory, checks every mod in load order.
Inside a game directory validate finds `content\base` by itself; elsewhere
pass `--game <game directory>` so it can resolve base textures, model IDs,
`basedOn` and handling lines. `--verbose` also prints notes.

Validate runs the code the game uses to build models, so an error is
something the game rejects: it then uses the lower layer's asset instead.
A warning is something the game ignores or changes. Each finding names the
file and the node, mesh or material and says how to fix it. The exit code
is 0 when there are no errors.

## Troubleshooting

The plugin writes no log; `validate` is the place to look.

- **The car looks vanilla.** The mod folder path is wrong (it must be
  `mods/<mod>/vehicles/<model>/`), or the asset has an error and the game
  fell back to the base one: run validate.
- **White or missing textures.** A `uri` does not resolve; validate lists
  it. Relative paths count from the glb's folder.
- **Colours are slightly off.** A colour attribute is Byte Color; convert it
  to Color (float).
- **Faces missing after re-import.** Faces that share their vertices with
  another face, imported with the plain glTF importer; import with the
  add-on.
- **Something else looks stale.** Close the game and delete `cache`; it is
  rebuilt at the next start. Never delete `mods/ids.json`.
