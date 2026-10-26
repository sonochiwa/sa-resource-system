# Resource System Modding Guide

A walk through the common tasks. The rules behind each step, and every key
and value, are in the [format specification](format.md).

## What changes for modders

GTA San Andreas keeps its models in DFF, textures in TXD, animations in IFP
and collision in COL files packed into IMG archives, with IDE lines and data
files holding everything else. With Resource System the game reads:

- one glTF binary file (`.glb`) per model, holding meshes, textures,
  collision and 2D effects, and on its root node the data of its IDE,
  handling and carcols lines;
- plain folders instead of IMG archives, so a mod is a folder, or a zip,
  that mirrors the converted content and replaces whole assets.

You edit models and their data in Blender (the Resource System add-on has a
panel for the data) or any glTF editor that keeps node extras, and check
the result with `ResourceConverter validate` before you start the game.

After the conversion the game reads none of its IMG archives or its DFF,
TXD, IFP, COL, IDE and IPL files; everything comes from `content` and
the mods.

`convert-data` copies remaining native files from `data/` unchanged into
`content/data/`, including fonts, global gameplay tables, decisions, train
tracks and the main script. Replace complete files at the same path in a
folder or ZIP mod. Files are resolved through the game's CFileMgr read API;
writes and user files keep their original paths. Original data/text/models
paths are not fallback sources. Startup and whole-game/base-content validate
check required entry files; supply missing files in content or a mod.
Native syntax/bytecode is not checked by validate, so test
edits in-game. Converted archives/model formats, level descriptors and
carmods.dat are excluded (format section 1).
For converted vehicles, edit handling and colour fields in the asset:
moving native tables does not supersede the entries embedded in GLB.

Localizations keep their native GXT format under `content/text`; conversion
copies available GXT files unchanged. Put a complete `text/american.gxt`
(or another game-selected language filename) in a folder or ZIP mod. The
same file supplies main and mission text; individual keys are not merged,
and adding files does not extend the language menu. Validate does not check
native GXT tables/encoding: test the menu and mission text in-game. All five
standard language files must be present in the resolved layers. User
mission-pack GXT files in Documents keep their old paths. Keep the original
`text` folder until checks pass and other plugins no longer need it.
Remove the original `data` folder only after conversion and game checks,
and only if other installed plugins do not need its physical files.
`convert-data` also copies `models/effects.fxp` to `content/data/effects.fxp`.
After conversion, `models` can be removed if no other mod needs files there.
To replace the FX project, put a complete native `data/effects.fxp` in a
folder or ZIP mod; its textures remain in `textures/effects`. Validate
does not check FX project syntax, so test edited effects in-game.
Original asset folders such as `models/txd`
may be absent; texture loading follows the game's logical directory.

Car recordings under `recordings/` and streamed scripts under `scripts/`
keep their native `.rrr` and `.scm` formats. Replace them at the same path
in a mod and preserve the registration order in `maps/streaming.json`
(format section 14). The Blender add-on edits glTF assets; recording frames
and script bytecode need native-format tools and in-game checks because
`ResourceConverter validate` does not inspect their binary payloads.

## Folder layout

```text
<game>/
  gta_sa.exe
  ResourceConverter.exe
  scripts/ResourceSystem.asi
  content/                 converted content; never edit it
    vehicles/infernus.glb
    vehicles/upgrades/spl_a_l_b.glb
    peds/male01.glb
    anims/ped.glb
    objects/vegepart/kb_planter+bush.glb
    ui/hud/                PNG files and asset.json
    textures/shared/vehicle/
  mods/
    load-order.json        optional
    ids.json               written by the game: IDs of new models; keep it
    my-infernus/           a folder mod
    new-cars.zip           a zip mod
  cache/                   rebuilt when deleted; delete it with the game closed
```

A mod has the same folders as `content`. An asset is one glb in the folder
of its kind: `vehicles`, `vehicles/upgrades`, `peds`, `clothes/models`,
`anims`, `weapons`, `objects` or `cutscene/models`. The folder decides what
the glb is; in `objects` its data does (a draw distance makes an object,
`timeOn` and `timeOff` a timed object, `animationBlock` an animated one).
Its logical path is the file path inside the mod without `.glb`, for
example `vehicles/infernus`. The file name is the model name the game
uses:

- at most 23 characters (animation libraries: 15);
- no spaces, since the game splits its IDE lines at spaces (folders above
  it may hold them);
- no commas and none of `< > : " | ? *` in any file or folder name, and no
  name ending in a space or a dot (format section 2.2);
- unique across all mods and the base content, ignoring case.

The glb carries everything: its data in the `gtasa` custom property of the
root node, its own textures embedded (with the vanilla DDS of each), and
the images no material uses, such as weapon icons, which join the model's
dictionary too. Textures several models share stay PNG files under
`textures/` that the glb names by `uri`.

## Mods, zips and load order

Conversion replaces complete output files individually. If a conversion
is interrupted, rerun the same command to finish the remaining content.
Already complete files remain complete, but the whole content tree may
still mix old and new results until conversion succeeds. A hard stop may
leave `.rs-<process>-<counter>.tmp` siblings; with the converter closed,
these temporary files can be removed. Do not distribute them with a mod.

- Every folder and every `.zip` in `mods/` is a mod.
- A zip whose root holds exactly one folder and no files uses that folder as
  the mod root unless it is a content folder such as `vehicles`, `clothes`,
  `textures`, `maps` or `plants`. Choose a different name for a wrapper.
  Both `my-mod.zip/vehicles/...` and
  `my-mod.zip/my-mod/vehicles/...` work. Zips are extracted into
  `cache/mods/` and extracted again when the zip changes.
- A folder and a zip with the same name are both ignored.
- Without `load-order.json` mods load in alphabetical order, and a later mod
  wins. With it, the listed mods load first, lowest priority first, and
  unlisted mods load after them alphabetically:

  ```json
  {"order": ["base-fixes", "my-infernus", "new-cars.zip"]}
  ```

- An asset is replaced whole: a mod's `vehicles/infernus.glb` replaces the
  base glb with its data. Data and models are never merged.
- A mod asset the game cannot use falls back to the same path in the next
  lower layer, and finally to the base content. An asset that no layer can
  build is not loaded.

## Replace a car

1. In Blender, import `content/vehicles/infernus.glb` with
   **File > Import > GTA SA Resource System (.glb)**.
2. Edit the model. Keep the `gtasa` data of the nodes and materials; the
   **Asset** panel shows the car's data (handling, colours, flags).
3. Export with **File > Export > GTA SA Resource System (.glb)** to
   `mods/my-infernus/vehicles/infernus.glb`.
4. Run `ResourceConverter validate mods\my-infernus`. The add-on runs it
   after each export when the converter path is set.

The replacement keeps the vanilla model ID (411), so scripts, map files and
servers still spawn it. `legacyId` in a replacing glb may only repeat that
ID.

Shared vehicle textures (`vehiclegeneric256`, lights, plates) stay in
`content/textures/shared/vehicle/`; the glb names them by a relative
`uri` such as `../textures/shared/vehicle/vehiclegeneric256.png`, which
resolves through all layers. The add-on keeps these references when you do
not change the image; an image you paint over is embedded in the glb and
belongs to your model only.

Converted textures also carry the vanilla compressed texture as a DDS next
to their PNG, inside the glb or as a `.dds` file. The game uses the DDS
only while the PNG is the one it was made from, so the vanilla texels stay
exact and an edited PNG always shows your edit. The add-on keeps the DDS of
every image you do not change.

## Prepare vehicle components in Blender

Start with **Create from Reference GLB** using a vehicle of the same class.
Set the matching `ResourceConverter.exe` in the add-on preferences. In the
Asset panel, **Add Vehicle Component** lists that class's part pivots,
position dummies, extras and tuning mounts, read from the loader's own
tables through the converter. Boats, aircraft, bikes and trains have their
own lists; automobile tuning mounts are not offered to other classes.

Place the 3D cursor where the new component belongs, choose its parent and
create it. A part is an empty pivot: parent your mesh members below it and
keep the hinge or wheel centre at that pivot. A main-wheel tooltip marks
the wheel whose first mesh is copied to the class's other wheels. Dummies
carry positions and do not draw geometry; mounts carry no meshes either.
A dummy exactly at the model origin is absent in game. Extras are attached
under the chassis or root according to the class's rules.

Existing components are not duplicated, including damaged/low-detail part
variants. Use their existing pivot and edit or add its mesh members. Normal
and damaged mounts of slots that support both remain separate entries.
The tool does not create a finished car, invent part geometry or collision,
or change its handling. Export with the native add-on and validate against
your converted game before use.

Select your own mesh members and use **Attach Vehicle Meshes**, choosing
their part pivot. The tool copies shared mesh data, bakes placement into
the pivot's space and keeps world geometry in place. Mirroring keeps the
correct winding, UV corners and transformed normals; normal values remain
subject to Blender's storage precision. Static unselected children keep
their placement too. Apply modifiers first; constraints, animation and
shape keys are not baked. Constrained, animated or vertex-parented children
must be detached first. **State** and **Detail** either keep existing
settings or choose intact/damaged and full/low detail; damage states require
a part the class marks damageable. Dummies and tuning mounts do not take
render meshes. On a main wheel, join the wheel geometry into one mesh first:
only its first mesh is copied to the other wheels.

For a part without damaged geometry, select all its intact render meshes
and use **Create Damaged Variants**. The selected originals get `state: ok`;
independent copies get `state: damaged` and retain their placement and
detail level. Selected parent/child relationships are copied. Intact
originals are hidden in the viewport while the copies are selected for
reshaping; both versions still export. Materials and textures stay shared,
so make them independent if the damaged look needs different paint.
The tool copies the selected meshes, not an unselected subtree, and does
not invent dents. A part that already has damaged geometry at that detail
level is not duplicated: edit its existing version or attach additional
meshes with the desired state. Failed batches restore geometry, metadata,
parenting, visibility and transform channels.

The table can also be inspected without Blender:

```powershell
.\ResourceConverter.exe describe-vehicle automobile
```

The command prints JSON with `formatVersion: 1`, the vehicle type, component
entries and extra-attachment rules. Its data comes from the same tables
used to convert and load models. An unknown type or wrong arguments return
exit code 2. Older converters without this command cannot populate the
Blender component dialog; use the matching converter version.

## Add a new car

1. Model the car, or start from a vanilla one, and export it to
   `mods/new-cars/vehicles/mycar.glb`.
2. Set its data in the **Asset** panel, which writes the `gtasa` custom
   property of the root node. Leave out `legacyId`, so the game gives the
   car a free ID and records it in `mods/ids.json`:

   ```json
   {
     "role": "root",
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
   Trailer hitch positions use the new trailer's own geometry, so its
   parent need not be loaded when scanning for or attaching a tow link.
4. The new car starts from the handling line of its `basedOn` vehicle (or
   the line `handling.legacyName` names). To change a value, write the
   whole group in `handling`: every car key, or the complete `bike`,
   `flying` or `boat` object. A partial group is an error, and so is a car
   with neither `basedOn` nor `legacyName`, or one whose line is not a
   line a vehicle of `content` names. The game has room for 46
   vehicles with handling of their own; validate reports any beyond that.
5. The car's ID is in `mods/ids.json` once the game has started with the
   mod. Keep that file: the car keeps its ID while the mod path exists.
   Keep the vehicle mod with saves that use it, too. A saved car generator
   can still refer to that ID after the mod is removed and crash on load.
   Restore both the required mods and the ID table before using such a
   save; keeping the table alone does not replace the missing vehicle.

Validate with `--game` to check the complete `basedOn` chain. Missing
targets warn and are ignored. A cycle or a non-vehicle parent cannot supply
inherited behaviour or engine sounds; validate warns even when a known
`handling.legacyName` lets the model load. Without a handling line the
vehicle is rejected with a diagnostic.

For an imported vehicle, changing `legacyId` or `basedOn` in Blender keeps
the original mesh streams and frame order when the rest of the scene is
unchanged or its position edits pass the source-retention checks. Saved
wheel-reference records also support these identity edits after an upgrade.

Position edits to several rigid mesh parts can retain the original part
order and untouched buffers. This requires a fresh import, unchanged
shading and scene structure, and consistent movement of coincident points.
An ambiguous point mapping uses the regular export path.

When copying Maverick or Skimmer, review the moving rotor or propeller
parts. SilentPatch disables their original blurred parts through its
default per-model exceptions. A new model's ID and name do not inherit that
exception through `basedOn`. Give the new model suitable moving parts and
textures, or omit those optional moving parts to keep static ones.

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

The vanilla RC helicopters use `heli`, and the RC Baron uses `plane`.
`rcHeli` and `rcPlane` name the separate, unused fake aircraft classes.
For `rcHeli`, the loader checks and corrects the game's IDE type branch;
a conflicting patch can prevent this class from loading even when offline
validation succeeds (format section 7.2).

## Add a tuning part

A tuning part is an `upgrade` asset. Start from a vanilla part of the same
kind, for example `content/vehicles/upgrades/spl_a_l_b.glb` (the Elegy's
spoiler):

1. Export the part to `mods/my-parts/vehicles/upgrades/my_spoiler.glb`.
   Leave out `legacyId`; the part gets a free ID like any new model.
2. Model the part around its origin, which the game puts on the vehicle's
   mount for the slot (`ug_spoiler` for a spoiler). Meshes with
   `state: damaged` are its damaged look, with the `damageable` flag.
   Shared vehicle textures are named by `uri` as on a car; `plate: true`
   marks a number plate surface.
3. Say in the **Asset** panel where it goes, which vehicles take it and
   what the garages ask; the root's `gtasa` then holds:

   ```json
   {
     "role": "root",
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
- A vehicle's `wheels.model` can name a wheel upgrade to replace its own
  wheel mesh. Conversion resolves non-default IDE wheel IDs through the
  final loaded model catalog. It accepts registered `wheel_` parts from
  `veh_mods.ide`; other targets produce an explicit conversion error.
  Keep the wheel upgrade asset available at the emitted logical path.
  Bike and BMX steer angles are preserved without an ID lookup.
  In Blender, **Asset > wheels > Wheel model** offers **Choose Wheel GLB**,
  an explicit logical path, the own-wheel `null` value and removal of the
  override. The picker checks the upgrade's `slot: wheel`; other wheel
  settings stay unchanged. Export and validate against the game to resolve
  the reference. This field does not affect bike or BMX steer angles.
- A pair fitted together, such as left and right side skirts, names its
  partner in `linkedUpgrade`.
- `garages` takes `transfender`, `locoLowCo` and `wheelArchAngels`. Without
  `shop` the part is not sold; scripts and plugins can still fit it.
- A new car lists the parts it takes in its own `upgrades`, vanilla or new.
  To give an existing part to another existing car, replace the part's
  asset (copy its glb into the mod) and add the car to `vehicles`.
- A car takes 16 parts besides hydraulics and stereo, and a wheel set holds
  15 wheels; validate reports parts past these limits. A part listed twice
  in `upgrades` is taken, and counted, twice.
- Garage cars keep their parts through saves. Keep `mods/ids.json`: it keeps
  the part's ID. When a part's mod is removed, cars come out of the garage
  without it.

## Add a map object

A new world object is an `object` asset, placed by an IPL file of the mod:

1. Export the model to `mods/my-map/objects/my-map/my_crate.glb`. Give it
   collision nodes (boxes, spheres or a collision mesh, format section 11);
   without them the player walks through the object.
2. IPL lines give model IDs, so request a free ID in `legacyId`; validate
   reports an ID that is taken. The draw distance makes the glb an object:

   ```json
   {
     "role": "root",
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

4. Copy `content/maps/gta.dat` to `mods/my-map/maps/gta.dat` and add a
   line `IPL maps/my-map/my-map.ipl` at its end.
5. Run validate and start the game.

The game streams the collision of new objects by the area their placements
cover, one collision slot per folder of their glbs, so keep one map area
per folder. Two mods that both change `maps/gta.dat` replace each other's copy;
merge their `IPL` lines into one mod.

Long mod-folder paths are staged through short cache paths before the
game reads the level file. Keep the original IPL basename: it identifies
related streamed placements. The loader copies bytes without editing your
mod. A basename too long for the compact 61-byte path, or an unwritable
cache, prevents level preparation and is reported by the Debug log.

In Blender, **Export and Check > Add World Object Placement** reads an
exported world-object GLB with an explicit `legacyId`. It creates an arrow
marker in a separate placement scene at the 3D cursor, retaining your
resource scene and geometry. Add more markers or duplicate them and move
and rotate them in GTA world coordinates. The arrows mark origins and
orientation; they do not preview the model geometry. The marker's interior
and optional LOD target are editable in the same panel.

**Export Map Placements (.ipl)** writes every marker in that scene, ordered
by marker name, and derives LOD indices from the chosen targets. Save the
placement scene as a blend file to retain the markers and links. Keep the
source GLBs available: export checks that their names and IDs still match.
Register the IPL's logical path in your mod's `maps/gta.dat` as above. The
tool writes the IPL; it does not merge level files or reserve IDs for you.

IPL has no instance scale or shear; edit those in the model geometry.
Constraint/animated markers, cyclic or external LOD links and small tilts
that GTA discards are rejected before the destination changes. Use a Z
rotation or bake that small tilt into the model. Placement scenes export
as IPL; export GLBs from the resource scene. Validate the mod against your
game to check its resource IDs and dependencies, then check the placement
in game: the converter does not validate IPL transform or LOD semantics.

World object names hold at most 21 characters, the most a collision entry
stores. The game tests a large collision mesh in groups of neighbouring
faces taken from the face list, so keep faces that lie together together
in the mesh. A converted collision mesh may carry `faceOrder`, the vanilla
face order; delete it from the collision section after editing the mesh
(format section 11).

## Check vehicle data

`ResourceConverter verify --asset vehicles` compares the converted root
data with the original IDE, carcols.dat, carmods.dat and handling.cfg:
class, IDs, flags, extra rules, wheels, colours, upgrades and handling.
Use `--asset vehicles/infernus --glb <exported.glb>` for one exported car.
Intentional edits produce differences; inspect them and validate the mod.
This checks the converter's data representation. Root texture settings
are excluded from this data comparison; texture states are checked
separately. Gameplay still needs an in-game check.

## Check grass resources

For grass models in `plants/`, compare an exported GLB with its original
before publishing:

```powershell
.\ResourceConverter.exe verify 'D:\original game' 'D:\converted game' `
  --asset plants/grass0_1 --glb 'D:\my mod\plants\grass0_1.glb'
```

Keep its shared `textures/grass` dependencies available beside the GLB as
in the converted content. Run `--asset plants` without `--glb` to check the
whole converted category. Missing selections are errors. Edited geometry
will intentionally differ; inspect the differences and validate the mod,
then check how the game places and shades its grass.

Grass GLBs are plain files (format section 9.2). Leave the Blender Asset
category unset. The generic no-category/root-data warning means that
validate does not check an asset type or its root data; check grass
geometry with verify and inspect it in game.

To change grass colours, copy the complete `textures/grass/` texture set
into the mod, including `asset.json` and every image. Preserve the images'
alpha and update or remove each changed PNG's DDS sidecar. If an edited
model GLB also names a removed DDS, update that image or DDS link before
validating. The game supplies grass materials from this shared dictionary
and scatters the models over its existing ground surfaces. The model GLB
controls the shape of a plant; it does not define new planting locations.

## Edit mesh index lists

The **Mesh** panel edits `materialSlots` and `usedJoints`. Use **Derive From
Current Export** to fill either list from an actual temporary Resource
System export. Choose the resource folder first. The temporary export
leaves your mesh data and files unchanged.

Material positions describe where each exported primitive's material goes
in the native material list. Swap or reorder positions; every position
must occur once. This does not change the primitive draw order. Check the
list again after changing geometry or Blender material slots.

Used joints are indices into the exported skin's joint list, rather than
GTA bone IDs or Blender vertex-group positions. **Add Unused Skin Joint**
shows that export's names and GTA IDs beside the indices. Every joint with
a positive weight must stay listed, including tiny weights; unused joints
can be added or removed. Reordering preserves the native used-bone order.
Shared mesh users need matching export plans; make their mesh data
single-user if their skeletons differ.

**Check Against Current Export** validates the current list. **Use Loader
Default** removes it: primitive material order and ascending weighted
joints become the defaults. Empty lists also select those defaults.

## Retexture the UI

The HUD, fonts, menus, radar tiles, particles and loading screens are
folders of PNG files, with an `asset.json` for what the folder stands for
and how its textures are stored, since they have no glb to hold it:

1. Copy the whole folder, for example `content/ui/hud/`, to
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
| `paint` | `primary` .. `quaternary` slot; colour from `colors` |
| `light` | `headlightLeft headlightRight tailLightLeft tailLightRight` |
| `plate`, `plateBack` | Number plate text and background |
| `remap` | Paintjob placeholder; each glTF material variant is one paintjob |
| `dirt` | Dirt texture (visible with SilentPatch's dirt fix) |
| `envMap` | Reflection: `mode` `wave` or `camera`, optional `texture` |

## Ped models with separate parts

A ped GLB may contain separate meshes for the body, clothes and shoes.
Bind every part to the same armature with all 32 stock bones, apply mesh
transforms and export the parts together. Keep their bind pose, nearest
joint ancestor and mesh `normals` and `lit` settings the same. Different
skin joint orders are allowed.

The loader combines the parts into one model, preserving materials and
weights. All parts appear together; this does not add clothing selection
or change the player clothing format. The combined model must fit within
65535 vertices after export. Run `ResourceConverter validate` to check
the joint nodes, bind matrices, skin data and combined vertex count.

In the Blender add-on, set the Asset folder to `peds`. The **Ped Parts**
panel lists every mesh part and its shared armature. Use **Check Ped Parts**
before **Export Ped GLB**. The check reports different armatures, missing
stock bone IDs, a skeleton without one root bone, parts on different bone
parents, incompatible mesh settings and vertices without bone weights.
Apply mesh transforms when warned.
Every vertex needs at least one positive bone weight. The loader and
validate reject all-zero, negative or non-finite weights; check vertex
groups on newly created accessories as well as on separated clothing.
Render-mesh coordinates must also be finite after node transforms. Validate
reports NaN, infinity or transform overflow with the mesh, primitive and
vertex; repair those coordinates or transforms before exporting again.
Joint indices must name bones within the skin; a 16-bit index that exceeds
255 is rejected before it can wrap to a different bone. Validate reports
the original index and vertex.
Blender's scene check reports non-finite vertex coordinates before a ped
or clothing export writes the file. Validate also checks the baked result.
The skeleton must belong to the scene being exported, for both ped parts
and CJ clothing shapes; an armature kept only in another scene is not exported.
Material checks for these exports include the scene's mesh slots and
material variants; unrelated materials in another scene do not block export.
The Blender check rejects negative and non-finite bone weights before
export too; weights in groups that do not name bones do not skin a vertex.
For a new coloured material, enable **Use Nodes** and set the **Base Color**
on its Principled BSDF node. Blender's glTF export does not use the viewport
diffuse colour as that node's colour; changing only the viewport colour can
leave the exported part grey.
With **Check the scene first** enabled, scene errors cancel a ped export
before writing the file. Warnings do not cancel it. Export includes every
part in the active scene, even hidden or unselected ones; keep only this
ped in that scene.
The converter still checks the exported skins and vertex count, including
vertices added at UV and normal seams.

To build a ped with clothing and a rigid head accessory:

1. Import a converted `peds/<name>.glb` into a scene containing only that
   ped. Keep the imported armature and its bone IDs.
2. In Edit Mode, select the clothing or shoe faces and use **Separate в†’
   Selection**. This preserves their vertex groups and weights. Give the
   resulting objects useful names such as `body`, `jacket` and `shoes`.
3. Model the accessory against the imported head in its rest pose. Check
   the mesh's local axes when positioning a visor or other small part.
4. In Object Mode, select only the new unskinned accessory meshes and click
   **Bind Rigid Accessory** in **Ped Parts**. Choose the existing skeleton
   and a bone; when there is one skeleton, its head bone (`boneId` `5`) is
   selected initially. The tool adds the Armature modifier and assigns every
   vertex weight `1.0` on that bone. It bakes the accessory's transforms into
   the other parts' bind space without moving its geometry, and matches
   their `normals` and `lit` settings. Shared mesh data is copied, so other
   objects using that data keep their geometry.
   Nonuniform and mirrored transforms also preserve the corner normals
   through inverse-transpose baking, with winding and UV corners kept
   together. Custom normals use Blender's packed precision.
   Reset the skeleton pose and apply the existing ped parts' mesh transforms
   first. Apply modifiers on the new meshes before binding. Existing skin
   modifiers or bone groups, shape keys, constraints and animation are
   rejected rather than overwritten. Use Undo to revert a completed bind.
5. Enable **Use Nodes** on new materials and set the Principled BSDF
   **Base Color**. Check texture assignments and the accessory's position
   with the rig posed.
6. Run **Check Ped Parts**, resolve errors and apply mesh transforms when
   warned. Export through **Export Ped GLB** to
   `mods/my-ped/peds/<name>.glb`.
7. Run `ResourceConverter validate mods/my-ped --game .` from the game
   directory. A folder mod may contain just this GLB. A ZIP mod may contain
   `peds/<name>.glb` directly, with no wrapper directory.
8. Check the exported ped in walking, crouching, jumping, weapon use and
   car entry animations. Inspect the accessory from several camera angles
   and make sure nearby world objects are not mistaken for detached parts.

## Transfer skin weights

Place an unskinned body or garment mesh over a weighted reference in its
rest pose. Select the target meshes, use **Transfer Skin Weights** in the
Asset panel and choose the reference mesh. The tool interpolates the
reference triangle's bone weights at each target vertex's nearest surface
point, binds the targets to that skeleton and preserves their placement.
For CJ clothes, use the normal body shape as the reference, then select the
weighted garment and run **Prepare CJ Clothing Shapes**.

**Max distance** is the allowed distance in Blender units from the reference
surface, initially 0.25. Any vertex outside it cancels the whole batch.
Each result has at most four positive influences. **Max discarded share**,
initially 0.05, limits the weight lost when interpolation involves more
than four bones. A larger loss cancels the batch; otherwise the strongest
four are normalized and the report shows the affected count and largest
discarded share. Small positive influences are kept when the count fits.

The reference needs valid bone IDs, weights and a reset pose. Apply target
modifiers first; existing skin groups, shape keys, constraints and animation
are not overwritten. Other vertex groups and other users of a shared mesh
stay unchanged. Failure restores every target, including partial binding.

Nearest-surface matching cannot decide which limb a garment should follow
where surfaces overlap. Inspect the transferred weights and poses, correct
them with Blender's weight tools where needed, then check and validate the
export. A completed transfer is not a guarantee of artist-approved motion.

Converted DFF vertices that list one bone in several slots combine those
slots into one influence. The game normalizes the weights again when it
registers a skinned clump, so this combination can produce small rounding
differences in runtime weights even when the stored per-bone sums match.

## CJ clothing

CJ's body is rebuilt by the game's clothing system. Edit the clothing
part meshes and their images under `clothes/`; changing only the initial
images in `peds/player.glb` does not change the rebuilt body. Its texture
dictionary is shared with the player and can be replaced during a clothes
or body-stat change. Keep the initial model images when exporting it.

To start with your own garment, select one mesh with an Armature modifier
and valid weights on a skeleton with GTA bone IDs, then use **Prepare CJ
Clothing Shapes** in the Asset panel. It copies the skeleton and geometry
into a separate scene in the skeleton's bind space, creates `normal`,
`fat` and `ripped` meshes, and generates vertex IDs when none exist.
The three shapes start identical. Sculpt their positions to fit each body;
the tool does not invent fat or muscle geometry or register a shop item.
Export under an existing item's name to replace it; a new item also needs
the game's clothing and shopping data to reference that name.

Unwrap the mesh before preparing the three shapes, or add a UV map to each
shape before export. Clothing requires a first UV map and enabled mesh
normals even when its materials have no textures: the game's body blender
reads both. Scene checks and the converter reject missing streams.

Quads and polygons are triangulated before duplication so later shape
edits cannot pick different diagonals. UVs, weights and custom normals
are kept through triangulation. Nonuniform and mirrored transforms bake
normals with the inverse transpose and retain their corner association;
Blender's packed custom-normal precision still applies.
Apply geometry modifiers first; source
shape keys, constraints, animation, bone parenting and envelope-based
skinning are rejected. Source meshes and skeletons remain in their scene.

**Edit Normal**, **Edit Fat** and **Edit Muscle** end the clothing preview,
show the chosen original mesh and select it for editing. The other shapes
are hidden but are still checked and exported. Keep their vertex IDs,
triangles and material assignments in agreement.

Set the Asset folder to `clothes/models`. In the **CJ Clothing** panel,
check that the item has one mesh for each `bodyShape`: `normal`, `fat` and
`ripped`. Set `bodyShape` in each mesh object's Node panel. These are three
separate meshes, not Blender shape keys. Bind them to one armature with
1-64 bones, unique non-negative `boneId` values and one root bone.

Keep the `_VERTEX_ID` Float attribute on the Point domain when editing
converted clothes. It identifies matching vertices across body shapes,
including vertices split at seams. IDs must cover every integer from zero
to the largest. Edit positions without changing the matching triangles,
winding or material assignments between shapes. Without this attribute,
the exported vertex order decides correspondence; the scene check warns.

Use **Check Clothing** before **Export Clothing GLB**. With **Check the
scene first** enabled, errors cancel export before writing the file.
Hidden and unselected shapes in the active scene are included; meshes
from other scenes and imported bone display helpers are excluded.
Run `ResourceConverter validate` on the result: the exporter may change
vertex and primitive order, which only the exported GLB can verify.
Clothing materials are untextured in game; put textures under
`clothes/textures/<dictionary>/` as described in format section 8.2.
Keep `torso`, `torso_fat` and `torso_ripped` at matching dimensions, and
likewise the `legs` variants. A partial mod must also match the base PNGs
it leaves in place. Tattoo and clothing overlays must match their target
body canvas; the game does not resize layers. Validate checks the body
variant families, but cannot infer a custom overlay's target from external
clothes.dat or shopping.dat references.
Blender can change imported custom normals slightly during a round trip;
check the shading of the exported item.

The **CJ Clothing** preview buttons show **Normal**, **Fat** or **Muscle**
alone. Each mode creates a temporary copy. **Blend** blends positions and UVs by
`_VERTEX_ID` (or vertex index without IDs). Fat and Muscle use game stat
values from 0 to 1000: fat starts contributing above 200, muscle is divided
by 1000, and their shares are normalized when their sum reaches one.
The panel shows the resulting percentages. The blended copy keeps the normal
shape's skin weights; posed skin-weight blending is not previewed.

Under **Preview texture dictionaries**, choose a folder of converted PNGs
for **Normal dictionary** and optionally folders for **Fat** and **Muscle**.
Empty variant folders use the normal folder, preferring `_fat` and `_ripped`
images when present. Otherwise the preview uses the first normal image in
descending filename order. Images must have matching dimensions. The preview
mixes RGB using the body-shape shares, keeps normal alpha and samples texels
with nearest filtering. It previews the selected dictionaries; body, tattoo
and clothing-layer composition is not included. Source materials and PNGs
stay unchanged, and these folder choices are never exported.
Use **Off** before editing the source meshes. It restores their previous
visibility. Export and saving a `.blend` temporarily remove the preview,
then restore it; GLBs and saved scenes keep the three original shapes.

## Prepare weapons and tuning parts in Blender

Select your own unskinned meshes in Object Mode and place the 3D cursor at
their intended model origin. In **GTA SA > Asset**, **Prepare Weapon Model**
and **Prepare Tuning Part** copy them into a separate scene with root data.
The cursor becomes zero; geometry, UVs and custom normals are baked into
that space. Source objects and meshes stay unchanged. Materials and
textures remain shared, so make them single-user before independent edits.
Apply modifiers first; animated, constrained or skinned meshes are rejected.

For a weapon, choose its model name and optionally a HUD icon PNG. The PNG
is packed and retained as `<model>icon`, including after saving the blend
or renaming the Blender image. Other scenes' equally named icons are
excluded. Edit this packed image for your icon; the exported dictionary
name stays the one assigned at preparation. Export to
`weapons/<model>.glb`. Replacing `colt45.glb`, for example, uses the existing
weapon entry. A new model path still needs `data/weapon.dat` to use its ID;
this tool does not create a weapon type. Special mesh roles are preserved
when already assigned; crosshairs and behaviour need separate authoring.

For tuning, choose a slot and logical vehicle paths, one per line, such as
`vehicles/sultan`. Wheel parts instead choose a wheel set, 0-3. Enable
**Sell in garages** to supply a price, garage and ASCII display name.
Export to `vehicles/upgrades/<model>.glb` and validate with your game folder
to check vehicle fitment, mounts and shop data. The vehicle still needs the
right tuning mount or replacement part; the tool does not add one. Existing
mesh states and LODs are retained, including inherited values. Damaged
geometry needs an intact version too. Limits remain 16 ordinary parts per
vehicle, 15 wheels per set and 30 linked pairs, as in the format specification.

## Install the Blender add-on

The add-on needs Blender 5.2 or later and is installed separately from
`ResourceSystem.asi`. An extension ZIP contains the add-on, format schema,
manifest and license; it contains no game files.

To build an installable extension ZIP from this checkout, run Blender's
package command (use the path to `blender.exe` if it is not on PATH):

```powershell
blender --background --command extension build `
  --source-dir extras/blender/resource_system --output-dir build
```

In **Edit > Preferences > Get Extensions**, open the menu and choose
**Install from Disk**, then select the extension ZIP. Use the ZIP built
above, or a separately supplied Resource System Blender ZIP. The plugin
release ZIP and GitHub's repository source ZIP are not extension packages.
In **Edit > Preferences > Add-ons**, enable **GTA SA Resource System** if
it was not enabled during installation.

To update an extension installation, use **Install from Disk** with the
new Resource System Blender ZIP in the same extension repository, then
restart Blender. The converter and game-directory preferences stay with
that installation. Existing `.blend` projects can be reopened and exported
with the updated add-on. Save your edits before replacing the extension.

In the add-on's preferences set **ResourceConverter.exe** and the **Game
directory** (the folder with `content`). Every export is then validated,
and **Show as in game** takes the paint palette from the game's
`content/data/carcols.dat`. The original `data/carcols.dat` is not used by
the preview; keep the converted native palette in your selected game.

For a manual installation, copy
[`extras/blender/resource_system`](../extras/blender/resource_system) into
`%APPDATA%\Blender Foundation\Blender\5.2\scripts\addons\`, then enable
the add-on and set its preferences as above. Use one installation method
to avoid enabling duplicate copies.

## Create a resource

In the **GTA SA > Asset** panel, **New World Object** creates a separate
scene with a one-metre box, a material, box collision and root data. Edit
the mesh and collision, then export to `objects/<model>.glb`. The template
has no requested model ID: a new path receives one when the game loads it.
Placing the object in a map still needs an IPL and a stable requested ID
as described in the format specification.

**Create from Reference GLB** starts a separate scene from a GLB you
converted from your own game. Choose a file inside its category folder,
such as `peds`, `vehicles` or `clothes/models`. The reference file and
existing Blender scenes stay unchanged; imported skeletons, parts and
resource data provide an editable starting point.

With **Create a new model** enabled, enter a unique model name. The new
root drops `legacyId`; a vehicle also sets `basedOn` to the reference's
logical path, preserving its game behaviour. The reference asset must
exist in the destination game. Export to a new path in the same category.
New weapon models still need the game's weapon data to use them.

Turn **Create a new model** off to prepare a replacement. This keeps the
reference's model name and requested ID; export to its original logical
path inside your mod. Use this mode for CJ clothing, animation libraries
and cutscene models, whose names are referenced by other game files.
It does not register new clothing items or animation blocks.

The tools require Object Mode. Invalid names or references cancel before
creating a scene; a failed import restores the previous scene and removes
data created by that attempt. Export only the active resource scene, use
the correct category folder, and run validate against your game before
installing the mod. Shared texture references still need the corresponding
converted textures in that game.

## Import and export

Use **File > Import > GTA SA Resource System (.glb)** and **File > Export >
GTA SA Resource System (.glb)**, not the plain glTF entries. They set the
glTF options that keep the format's data: custom properties (the export
always writes them; without them the glb has no asset data and the game
skips it), vertex colour and custom attributes, lights, tangents, skins,
material variants, images no material uses and one animation per action.
Both take the asset's folder from the file's path, so export into the
folder of its kind. Export includes only the active scene, even when the
blend holds other assets. It writes a temporary GLB beside the destination
and replaces the destination only after glTF export and restoration succeed.
An export or restoration error preserves the previous file. Converter
validation still runs after the completed file is written.
Each validation attempt replaces the `GTA SA validate` text block. A missing
or unlaunchable configured converter produces an error there and in the
notification; an empty converter path reports that validation was not run.
After export the add-on restores what Blender
changes: textures that came from a shared file and were not edited are
referenced by their `uri` again, the texture each image is first used by
gets back its original filter, every texture whose image you did not change
gets its DDS back, and 32-bit values Blender can only hold as negative
numbers (skin matrix words) are written back as stored. On import, a face
that uses the same vertices as another face (the back of a double-sided
surface) gets copies of them, since Blender keeps one face per set of
vertices.
Images with Blender's `.001` suffix keep their own path, sampler and DDS
metadata during export; their game texture names still follow the format's
suffix rule.
Export merges identical copies with the same game texture name, image bytes
and DDS alternative. Different image bytes, DDS alternatives or explicit
material filters stay separate. References are remapped; existing buffer
views are retained because other data may share their storage.

Model exports keep images used by the active scene's material graphs,
exported material variants, MatFX references and root `textures` settings.
Images belonging to other scenes are excluded. Declare an intentional
unused dictionary image in the root's `textures` settings, including weapon
icons that no material samples. Scene checks use the active scene's
materials and connected images too.

## The GTA SA sidebar

Press **N** in the 3D viewport and open the **GTA SA** tab:

- **Asset**: the data on the root node. **Folder** is the category folder
  the glb goes in, which gives the type; the panel then lists that type's
  keys: a vehicle's handling, colours (`12 1, 64 1`), class and flags, an
  object's draw distance and flags, a library's `preload`, and so on. In
  `objects`, **Change** turns the data into another kind of world object.
  The folder is saved per Blender scene and restored when reopening the
  `.blend`; this editor setting is excluded from the exported GLB.
  Wheel upgrades have **Wheel sets** controls for adding, editing, removing
  and reordering memberships. Choose set 0-3 and optionally a menu position
  0-14; without it the wheel follows explicitly positioned entries. Moving
  a membership row does not change its position within the wheel set.
  **Dictionary texture settings** edits unused images such as weapon HUD
  icons: add a game texture name and set only the hints you want to override.
  Unchecked hints stay absent. Filtering and wrapping accept their named
  choices or **Stored numeric mode** to retain the original RenderWare value.
  An optional **Packed Blender image** binds that exact image to the game
  name, surviving Blender renames and equally named images in other scenes.
  Pack the image first; this editor does not load or change image pixels.
  One image has one dictionary name on each root; load a separate packed
  image for another name. Copies of an owned image can make its binding
  ambiguous; export then preserves the destination and asks you to assign
  a separately loaded packed image. Removing settings clears the binding and
  keeps the Blender image. Unused images without a declaration are excluded
  from exports; sampled textures keep their material-slot hints instead.
  Vehicle **Extra selection rules** edits up to two rules, A then B. Choose
  `always`, `onlyWhenRaining`, `maybeHide` or `fullRandom`; an optional ordered
  list names up to three distinct extra indices, 1-6. These refer to existing
  extra components; the editor does not create geometry. Moving a rule swaps
  its A/B position and preserves its indices. `fullRandom` ignores its stored
  list. Remove both rules to return to the stock random-selection fallback.
- **View**: **Show as in game** (below).
- **Node**: the `gtasa` data of the active object: role, side, index,
  state, lod, dummy, upgrade mount, bone ID, and the collision, corona and
  effect sections. Each value offers the allowed values; the panel adds the
  keys a choice requires and hides the ones it forbids. **Add GTA SA data**
  creates an empty `gtasa` to fill in.
- **Mesh**: `normals`, `lit` and `pipeline` of the active mesh.
- **Material**: paint, light, plate, remap, dirt, reflection, specular,
  texture hints, collision surface, and the UV animation editor below.
- **Export and Check**: import, export, **Check Scene** and **Validate
  File**.

### Preserve imported model data

Import a model GLB into an empty scene. The add-on records the
complete exported scene and keeps the original asset inside the `.blend`.
If an export still matches that record, it writes the original asset,
preserving transforms and bindings Blender cannot represent faithfully.
Saving and reopening the file retains this guard.

This applies to peds, vehicles, upgrades, weapons, objects, cutscene models
and plain model GLBs such as grass. Clothing and animation libraries use
their own retention rules. Changed model exports keep Blender's output;
compare them with `ResourceConverter verify` before publishing.

An edit to an existing root `drawDistance` or a vehicle's `wheels.model`
also retains the source geometry and frame data, including when combined
with supported position, normal and face edits below. The vehicle must
already have a `wheels` object; its other settings must remain unchanged.
Wheel references, explicit `null` and removing only the model field keep
their distinct values. The add-on resets those fields and the captured mesh
data for a temporary complete baseline check and restores the edited values
afterward. Other exported changes disable this path. Reimport models saved
before these records were introduced.

For a model with one render mesh, moving vertices can also retain the
original frames, bindings and other data. Rigid objects and grass without
modifiers can have several primitives sharing one source position stream;
separate collision and effect meshes must remain unchanged. For skinned
peds and cutscene models, several material primitives can share one source
position stream; the add-on transfers position deltas through the imported
skin correction and retains each primitive's material and triangle order.
This requires unchanged topology, weights, rig, modifiers, smoothing,
sharp flags, materials and resource data; shape keys and constraints
disable it.
Imported vertices must retain their source identity. For repeated faces,
the add-on records which imported copies belong to each source vertex.
Copies must receive identical position deltas to retain source bindings;
conflicting copy edits use Blender's output and keep those edits.
If moving vertices changes Blender's exported vertex merging, the add-on
temporarily restores their imported positions and checks the complete
baseline export. Any other exported change disables source retention.
For skinned models, consistent UV edits can accompany the position edits.
Use one UV layer and one shared float `TEXCOORD_0` stream across materials;
every corner and imported copy of each original point must agree on its
UV. The add-on checks an original-UV baseline and writes the edited UVs
into the source stream, preserving frames, bindings and other attributes.
Additional layers or new corner seams are outside this retention path.
Reimport older scenes to capture the UV baseline.
Guarded day-colour edits use the imported `Color` float attribute and one
shared `COLOR_0` accessor with the same point count as `POSITION`. Float
and normalized 16-bit RGB/RGBA streams are supported; RGB must stay opaque.
All corners and copies of each source point must agree. Other colour
layers, their names, domains and active/render choices must stay unchanged.
The colour bytes must not overlap another accessor. Sparse companion
accessors are outside this path; adjacent interleaved streams are allowed.
The add-on checks an original-colour baseline, then writes only edited
colour rows, preserving frames, bindings and unrelated streams. Values
must be finite and between zero and one. Reimport older scenes to capture
this baseline; added streams and colour seams use ordinary Blender export.
The retained source inside the `.blend` uses bounded text lines to keep
large models responsive during import. Earlier single-string records
remain readable; the original GLB and exported format are unchanged.
Original normals, or their absence, are retained unless their custom data
is edited. Normal edits can use the same guard when all primitives share
one existing normal stream. Every corner and imported copy of a source
vertex must agree exactly on the edited direction, or all must remain
untouched. The add-on reverses the imported skin correction for normals
and preserves every other source stream. Normal edits can be combined with
supported position and draw-distance edits.

Blender stores custom normals with limited precision: even directions set
together can differ between corners. Conflicting directions, smoothing
changes and adding previously absent normals use Blender's general export,
which can split vertices. Check that result with `verify`. Existing objects
or repeated imports disable retention. Save and reopen keeps the records.

Face edits can also retain source frames and bindings on a single skinned
mesh with one triangle-list primitive and existing float positions and
normals. The imported triangles must match the source before editing.
Keep surviving vertex weights, rig, modifiers, materials and
resource data unchanged, apart from an existing `drawDistance`. Export maps
the edited corners to the original vertices, keeps untouched source
attribute values and splits vertices
where different corner data requires it. The complete exported hierarchy,
bindings and other data must still match the recorded import.

Deleting vertices or faces, reversing faces and moving surviving vertices
can be combined. Rebuilt streams drop source points whose imported copies
were all deleted; points still used by another copy keep their source data.
An internal point attribute tracks the imported vertices across index
reordering and saving the file; it is not written to the GLB. Keep that
attribute intact. Missing, duplicated or invalid identities disable exact
source-row retention for those points. Reimport older `.blend` scenes to
create the vertex identity and joint correction records.

Added vertices and changed weights can also keep the source skeleton.
The add-on captures each joint's complete import correction, including
translation, and inverts the normalized weighted correction for each
current point. Stored positive weights keep their authored values. New or
ambiguous point identities use this reconstruction rather than another
point's source data. Corner attributes can split points. The original rig,
group names/order, modifiers, materials and other resource data must still
match; an existing `drawDistance` may change. The source needs one triangle
primitive, float positions/normals/weights, 8- or 16-bit joints and no
tangents. Other attribute layouts must match Blender's export layout when
their values need reconstruction. A singular weighted correction stops the
export with an error. Explicit `usedJoints` keeps its order and includes
newly weighted joints.

Newly imported models covered by skinned source retention can also move or
rotate existing rest bones. Keep bone names, parents, group order,
modifiers, materials and other resource data unchanged. This needs the same
supported skin streams, one joint hierarchy and explicit inverse binds.
The add-on transfers the rigid edit onto each source joint's affine frame,
preserving local stretch, shear and reflection, updates inverse binds and
reconstructs the mesh under the new import correction. Vertex, face and
weight edits can accompany the rest edit.
Unchanged imported point weights keep their original source rows when
their retained vertex identities remain valid, including values Blender
clips in its vertex groups. Changed weights use the authored Blender data.
The correction uses the serialized bind values and accounts for Blender's
bone display rotation and affine decomposition when recovering the edited
rest pose.
When mesh geometry and custom-normal data stay unchanged, source normal
bytes can also stay unchanged: the point's weights must still match and
the old and new skin corrections must give that normal directions within
`0.00001` per component. Geometry changes disable this reuse. This prevents
repeated rest edits from creating seams through normal decoding drift.

A disposable original-rest export checks the remaining scene data. Its
node transforms and inverse binds allow at most `0.000003` absolute
rounding from restoring Blender bones; other checked structure must match.
Renaming, adding or reparenting bones, incompatible streams, constraints,
changed resource data or an unrecoverable affine rotation stop this path
with an error. The previous destination and edited scene remain intact.
Reimport older `.blend` scenes for the rest-edit record. Earlier records
with the affine rest guard still reject unsafe rest edits; scenes without
either record retain Blender's general export behavior.

For supported model imports, Blender can decode an almost planar smooth
fan into a nonunit custom normal. The add-on separates edges incident to
the affected vertices and reapplies the imported normal directions. It
keeps positions and faces unchanged and requires the repaired directions
to agree within `0.0007` per component. Valid fans keep their smoothing.
An unrecoverable damaged fan reports an import error.
Zero-area faces are excluded: Blender cannot represent every custom normal
on such a face. Import keeps the face and its retained source data instead
of rejecting the model or changing its geometry.

Rebuilt geometry reuses private accessor slots and removes unused buffer
payload when the source has one embedded buffer and only known texture
extensions and Resource System metadata. Shared streams, inverse binds
and embedded image bytes stay intact. Unknown extensions or custom extras
keep their source payload conservatively, so repeated reimport/edit cycles
can still grow those files. The add-on does not rewrite the imported file.

Other edits use Blender's output and need native comparison with
`ResourceConverter verify --asset cutscenes`. The retained rest-edit path
does not support changes to the joint hierarchy or arbitrary affine bone
authoring in Blender.

### Preserve imported animation libraries

Import one `anims/` library into a fresh Blender file. The add-on stores
its original animation streams inside the `.blend`. An unchanged export
keeps their key counts, native values and clip metadata, including after
saving and reopening the file. Exported nodes must retain unique bone ID
or name bindings.

Changing curves disables source reuse for that transform channel; other
unchanged channels and clips keep their original streams and metadata.
When a channel's key times are unchanged, export keeps the original input
times and native timing metadata. Output values come from the edited
export; individual keys whose curve data is unchanged keep their original
values and stored-value overrides. Original values never replace changed
keys. If Blender omits a required input time, timing reuse is skipped.
Changing action metadata or adding curve paths disables channel reuse for
that clip. Changing rig rest transforms,
bindings, timing or NLA settings disables reuse for the whole library.
Constraints, drivers and curve modifiers also disable it. Edited channels
export Blender's keys and report a warning;
compare the exported library with `ResourceConverter verify --asset anims`
before publishing. Existing actions or repeated library imports disable
retention so another library's streams cannot overwrite those actions.

### Edit UV animations

Select a render mesh and its material. **Material > UV animations** offers
up to eight animations with names, optional slots 0-7 and optional durations
in seconds. Interpolation defaults to **parameter**; **linear** is preserved
for animations that use matrix keys. An unset slot is the list position;
an unset duration uses the
last key time. Reordering or removing entries preserves surviving slot
assignments by making their old implicit slots explicit when needed.
Names hold at most 31 UTF-8 bytes and cannot contain NUL characters; both
the editor and converter check the native string limit. Two animations
cannot share a slot, including entries with an empty name. An empty
name-only entry reserves its slot but attaches no animation.
Material data is shared by all its
users; make the material single-user before independent edits.

A name-only entry uses the engine's placeholder. **Create Identity Keys**
adds identity keys at 0 and 1 second without changing an existing duration.
Append a key, insert before a displayed key, or edit its time and six stored
UV values. Parameter keys are `[theta,scaleU,scaleV,skew,offsetU,offsetV]`,
with rotation in radians; linear keys are `[a,b,c,d,tx,ty]`. Changing
interpolation does not convert existing keys. Keys stay in time order;
equal times keep their
original order. Opening keys at time zero determine the native channel
grouping, so preserve that layout when editing an imported animation.
Each node needs at least two keys, and times must not decrease after
conversion to 32-bit floats. Repeated times are preserved. Duration must stay
at least 0.001 seconds in that precision;
zero is invalid. An unfinished single-key draft can remain in the editor,
but checking or exporting reports an error until it is completed or cleared.
**Clear Keys (Placeholder)** removes all keys deliberately. Removing the
last key individually is rejected; removing an animation removes its keys.

The key list shows 32 entries per page, with zero-based key indices. Dialogs
retain untouched values at their original precision and reject stale
material data. Edited values use Blender's stored float precision.
Stored keys retain signed zero, including the source spelling `-0`. Import
staging leaves the source file and relative image paths unchanged.
The editor writes the format's UV metadata; it does not convert Blender Actions
or play a viewport animation. Validate the exported resource and check its
animation in game before publishing it.

The same values are scriptable:

```python
wm = bpy.context.window_manager
wm.gtasa_object.role = "door"
wm.gtasa_object.side = "rr"
wm.gtasa_material.paint = "primary"
wm.gtasa_asset_vehicle.handling.mass = 1500.0
```

## Show as in game

An imported glb shows every node at once: intact and damaged parts on top
of each other, the low-detail body over the main one, one wheel, white
paint and every dummy. **Show as in game** in the **View** panel shows the
asset as the game draws it intact, close up and at rest; turning it off
puts back exactly what was there:

- Hidden: empties (dummies, frames, upgrade mounts), collision, effect,
  corona and breakable nodes, `state: damaged` and `lod: vlo` meshes as
  the loader inherits them, and on vehicles the root's mesh, meshes on
  dummies and mounts and `motion: moving` rotors and propellers.
- Vehicles: the main wheel's model is copied onto every other wheel, the
  left ones turned half a turn, with the second rear wheels of
  `doubleRwheels` handling, as the engine does (format.md 7.1); trains also
  get the front bogie's mesh on the rear bogie. The copies are linked
  duplicates in a `GTA SA game view` collection and follow edits of the
  model; the game also scales wheels by their wheel sizes at run time,
  which the view does not.
- Paint materials take the colour of their slot in the first `colors`
  combination, read from the game directory's palette. A slot the
  combination lacks keeps its colour.
- Extras stay visible, since the game picks them at random by
  `extraRules`; other types of asset only get their nodes hidden.

The view acts on the scene's asset as it was when turned on; turn it off
and on again after changing the model. It keeps its state on the window
manager, never on what the glb holds, and the add-on's import and export
turn it off while they run, so an export with the view on writes the same
file as with it off. Blender's own glTF export does not: turn the view off
before using it.

Saving a `.blend` temporarily removes the view's wheel copies and paint,
then restores the preview in the editor, including after a failed save.
The saved file opens with the original geometry, colours and visibility.
Loading another file or disabling the add-on also clears the preview.

## Reuse reference textures

For unchanged image textures, select the meshes and use **Reuse Reference
Textures**, then choose their converted source GLB. It matches texture names
and requires matching dimensions, color space and RGBA pixels. It packs the
source PNG and keeps its verified DDS and sampler data. Reference
compression, raster format and mip settings are copied to connected
Principled texture slots. Existing
RW filter/address values stay in place. Conflicting raster settings in a
shader group are rejected. Shared meshes, materials and node groups are
copied; other users retain their data. Use Undo to revert the operation.

Edited textures, renamed textures with no matching reference, and missing
images are rejected before any selected mesh changes. Resolve MatFX images
separately when they are not present in the material graphs. Export and
validate the result: changed shader graphs can combine channels and prevent
the original DDS from being restored, even with unchanged source images.

**Check Scene** and converter validation remain required after export.

## Check Scene

Imported clothing retains its source positions and normals when those
fields and the bind transforms are unchanged. Edits to a field use the
current Blender data instead. Geometry modifiers, shape keys or object
constraints disable this preservation. The source record stays in the
Blender file and is omitted from the exported GLB.

Ped and clothing exports preserve small positive bone weights that
Blender's glTF exporter normally discards. A vertex needs one to four
positive influences. Source mesh data and weights remain unchanged,
including when the export fails.

Ped and clothing exports keep their material images, MatFX references and
textures declared in the root's `textures` settings, including their DDS.
Images from unrelated scenes or unused Blender data are left out. To keep
an intentional unused texture in the model's dictionary, declare its name
in the root's `textures` settings. This changes only the export; images in
the Blender file remain available.

**Check Scene** keeps the latest results in **Export and Check**. Select a
result to read its full message, then use **Select Related Objects** to
select its visible, selectable objects in Object Mode. A mesh or material
shared by several objects selects its users in the current scene. Objects
with matching names do not replace the actual data's users. Image
warnings also find users through shader groups. For peds and clothing,
texture-name checks only include images used by their materials.
Hidden objects remain hidden. Results belong to the checked scene; run the
check again after editing or changing scenes. The Text Editor's **GTA SA Scene
Check** report keeps the full list. Checked exports refresh both reports,
including when a scene error cancels the export.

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
  keys (on the root an error, as validate reports it), frame names over 23
  and texture names over 31 characters.

## Validate

```powershell
.\ResourceConverter.exe validate mods\my-infernus
.\ResourceConverter.exe validate mods\new-cars.zip
.\ResourceConverter.exe validate mods\my-infernus\vehicles\infernus.glb
.\ResourceConverter.exe validate mods\my-hud\ui\hud
.\ResourceConverter.exe validate .
```

The last form, run in the game directory, checks every mod in load order.
Inside a game directory validate finds `content` by itself; elsewhere
pass `--game <game directory>` so it can resolve base textures, model IDs,
`basedOn` and handling lines. `--verbose` also prints notes.

Validate runs the code the game uses to build models, so an error is
something the game rejects: it then uses the lower layer's asset instead.
A warning is something the game ignores or changes. Each finding names the
file and the node, mesh or material and says how to fix it. The exit code
is 0 when there are no errors.

## Troubleshooting

The plugin writes no log; `validate` is the place to look.

- **The car looks vanilla.** The mod's file path is wrong (it must be
  `mods/<mod>/vehicles/<model>.glb`), the glb was exported without custom
  properties and has no asset data, or the asset has an error and the game
  fell back to the base one: run validate.
- **White or missing textures.** A `uri` does not resolve; validate lists
  it. Relative paths count from the glb's folder.
- **Colours are slightly off.** Import with the add-on to keep source day
  colours in Color (float) attributes. Converting an already imported Byte
  Color layer cannot recover discarded precision; reimport the source.
- **Faces missing after re-import.** Faces that share their vertices with
  another face, imported with the plain glTF importer; import with the
  add-on.
- **Something else looks stale.** Close the game and delete `cache`; it is
  rebuilt at the next start. Never delete `mods/ids.json`.

Level files in `maps/gta.dat` and `maps/default.dat` are checked by validate
for missing logical references and overlong IPL/TEXDICTION filenames.
Shorten names when
a cache-alias warning appears; successful staging also needs a writable cache.
