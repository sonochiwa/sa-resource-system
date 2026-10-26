# GTA SA Resource Format

The Resource System replaces the game's DFF, TXD, IFP, COL and IMG files with
glTF 2.0 binary files (`.glb`) and plain folders. Every asset is one glb that
carries its data on its root node. A mod is a folder or a zip of such files;
it replaces a vanilla asset by using the same path, or adds a new one under a
new path.

Companion file:
[`gtasa-extras.schema.json`](../src/converter/validate/schemas/gtasa-extras.schema.json),
JSON Schema 2020-12: the GTA data inside glb files, with the asset data of
each type, and the manifest of texture folders. `ResourceConverter validate`
checks a mod against it and against the rules below (section 16).

## 1. Game layout

The converter writes each output file through a unique temporary sibling
and replaces the destination only after writing, flushing and closing it.
A failed write or replacement leaves the previous destination intact.
This is per-file protection, not a transaction across the content tree.
Hard termination can leave a `<name>.rs-<process>-<counter>.tmp` sibling;
it is not an asset, and a later conversion uses a different temporary name.

```text
<game>/
  content/             converted vanilla content (do not edit)
  mods/
    load-order.json    optional: mod priority
    ids.json           IDs given to new assets (keep it)
    <mod>/             a folder mod
    <mod>.zip          a zip mod
  cache/               rebuilt automatically; delete only with the game closed
```

Native files under `data/` (handling.cfg, carcols.dat, weapon.dat, fonts.dat,
clothes.dat, shopping.dat, script/main.scm, decisions and train tracks) are
copied unchanged by `convert-data` into `content/data/`. Read-only opens
through the game's CFileMgr resolve the highest folder or ZIP layer at the
same `data/` path, including names relative to its logical directory.
There is no fallback to original data/text/models paths. Startup checks
required native entry files in the resolved layers and stops with an error
if any is missing or empty; whole-game or base-content validate runs the same
check. A partial mod is not required to contain the whole game. Writes and
update modes, user directories and files outside this game's data/text trees
are never redirected. Native syntax and bytecode are not parsed by validate: preserve
complete valid native files and test edits in-game. A whole file replaces
the lower layer's file; individual lines are not merged.
Relocating a native table does not change which values come from an asset's
GLB metadata. Vehicle handling and colour entries already stored in GLB
remain authoritative; use the asset fields to change those values. Native
files still provide the global tables and other values the engine reads.

`convert-data` also copies available `text/*.gxt` language files unchanged
to `content/text/`. GXT reads, including reopens for mission tables, resolve
through the same layers. The game selects the language filename; adding a
file does not add a new language to its menu. A whole GXT file replaces the
lower layer, preserving native table offsets; keys are not merged. Validate
does not inspect GXT headers, tables or text encoding, so use complete valid
files and check edited translations in-game. The five standard 1.0 US
language files must be available in the layers. User mission-pack text outside the game text
tree is unchanged. The old `text` directory may be removed after conversion
and checks if no other plugin needs its physical files. An absent source
`text` folder is reported by conversion without inventing replacement
language files; the incomplete installation fails whole-game validation
and startup until the missing content is supplied.

Legacy IMG/DFF/TXD/IFP/COL/IDE/IPL files are excluded from this native copy,
as are `data/default.dat`, `data/gta.dat` and `data/carmods.dat`. The level
descriptors remain under `maps/` and are checked there. carmods.dat is not read: the
upgrade assets and the vehicles' `upgrades` lists replace it, and the mod
garages take their parts and prices from the assets (7.4). The game opens
none of its IMG archives, DFF, TXD, IFP, COL, IDE or IPL files:
`ResourceConverter` needs them only to convert.

File-based texture dictionaries use CFileMgr's logical directory, including
when the original directory (such as `models/txd`) no longer exists.
Keep the old `data` directory until conversion and game checks succeed;
it can then be removed if no other mod needs its physical files. Plugins
using their own file APIs do not automatically acquire CFileMgr redirection.
`convert-data` copies `models/effects.fxp` unchanged to `data/effects.fxp`
inside content. The loader opens the highest layer's copy there; its
texture dictionary still comes from `textures/effects`. This file is
required; `models/effects.fxp` is never used as a fallback.
Once converted, the original `models` folder is unnecessary if it holds no
other files required by a different mod. The converter does not delete it.

## 2. Mods

### 2.1 Folders, zips and load order

- Every subdirectory and every `.zip` file of `mods/` is a mod. A zip whose
  root holds exactly one directory and no files uses that directory as the mod
  root, unless its name is a top-level content folder (section 3). Content
  folders, such as `vehicles`, `clothes`, `textures`, `maps` or `plants`, keep
  their name in the logical path even when they are the only folder. A wrapper
  must use a name other than a content folder. A folder and a zip with the same
  name are both rejected.
- `mods/load-order.json` sets the priority, lowest first:

  ```json
  {"order": ["base-fixes", "my-cars.zip"]}
  ```

  Names compare case-insensitively; zips are listed with `.zip`. Mods not
  listed load after the listed ones in alphabetical order (warning). Without
  the file all mods load alphabetically.
- `content` is always the lowest layer.

### 2.2 Paths and replacement

- Every asset has a logical path such as `vehicles/infernus` or
  `peds/male01`: the path of its glb inside the mod without `.glb`
  (`vehicles/infernus.glb`). The path is its identity: the same path in a
  higher layer replaces it.
- Paths are segments of printable ASCII separated by `/`, compared
  case-insensitively. A segment cannot be `.` or `..` or end with a space or
  a dot, and holds none of `< > : " | ? *`: a mod is the same as a folder or
  a zip, and Windows file names cannot hold these. No comma either: the
  game's line reader turns commas into spaces in the level, IDE and IPL lines
  that name paths and models (`CFileLoader::LoadLine`, 0x536F80). ASCII only,
  since a zip without the UTF-8 flag stores other characters in code page
  437.
- An asset glb is replaced whole, with its data and embedded images: there
  is no merging of data or glb content. The files a glb names by `uri`
  (shared textures under `textures/`, 13.1) are files of their own.
- A texture folder, a folder that contains `asset.json` (13.4), is replaced
  whole: when a mod provides `ui/hud/asset.json`, no file of `ui/hud/` from
  lower layers is used.
- Other files (shared textures, map and path files) are replaced file by
  file. A loose file placed inside another layer's texture folder is ignored
  (warning).
- If a mod's asset data is invalid or missing, the next lower layer's asset
  is used (the vanilla one for a base path). If its glb cannot be built when
  the game loads it, the next lower layer's copy of the asset is built
  instead; when no copy builds, the model or dictionary is not loaded (the
  game does not ask for it again, and whatever uses it stays invisible) and
  an animation library's block stays empty; no vanilla file is read instead.
  The plugin writes no log; `ResourceConverter validate` reports the errors
  behind both (section 16).

### 2.3 Names and IDs

- The model name is the last path segment, the glb's file name without
  `.glb`, as the game's files write it
  (`objects/dynamic2/CJ_FIREBIN_(L0).glb`), at most 23 characters (21 for world
  objects, the most a collision entry stores; 15 for animation libraries),
  without spaces, since the game splits IDE lines at spaces
  (`CFileLoader::LoadObject`, 0x5B3C60), and unique across all mods. Engine
  behaviour tied to names keeps working when you keep vanilla names (traffic
  lights and other special models, `_dy`/`_nt` night pairs, weapon icons).
- A mod at a vanilla path keeps the vanilla model ID.
- A new path gets a free model ID automatically, from the gaps between the
  vanilla IDs first; 18631-19999, where SA-MP places its objects, is used
  last. The ID is stored in `mods/ids.json` and kept while the path exists,
  also while the mod is disabled. To request a specific free ID, set
  `legacyId` (warning; an ID that is reserved or in use is an error).
- Scripts and plugins find new assets by logical path. IPL files place
  objects by model ID, so a new object that a mod's IPL places requests its
  ID with `legacyId` (14).

Saved games can require new vehicle assets that were enabled when saved.
`ids.json` reserves their numbers; it does not provide missing models.
Removing a required vehicle can make a saved car generator crash the game
on load. Restore the required mods and their ID table before loading that
save. `validate` checks installed assets, not references inside save files.

## 3. Asset types

An asset is one glb: `<category>/<name>.glb`. Its category folder gives its
type; below `objects/` its data does (section 4).

| Type | Vanilla source | Base file | The glb holds |
| --- | --- | --- | --- |
| `vehicle` | vehicles.ide `cars` | `vehicles/<model>.glb` | Vehicle parts with roles, collision, paintjobs (7) |
| `upgrade` | veh_mods.ide, carmods.dat | `vehicles/upgrades/<model>.glb` | A vehicle upgrade part: meshes and damaged meshes as an object's (7.4) |
| `ped` | peds.ide | `peds/<model>.glb` | Skinned meshes on the 32-bone ped skeleton (8.1) |
| `clothing` | player.img | `clothes/models/<item>.glb` | Three body-shape meshes (8.2) |
| `animationLibrary` | IFP files | `anims/<name>.glb` | A skeleton and one animation per clip (12) |
| `weapon` | default.ide `weap` | `weapons/<model>.glb` | Weapon mesh and weapon roles (9.1) |
| `object`, `timedObject` | IDE `objs`, `tobj` | `objects/<ide file>/<model>.glb` | Render meshes, damaged meshes, collision, effects (9.2) |
| `animatedObject` | IDE `anim` | `objects/<ide file>/<model>.glb` | A frame hierarchy the animation targets by name, optionally skinned (9.2) |
| `clump` | IDE `hier`, models loaded by name | `objects/<ide file>/<model>.glb`, `objects/named/<name>.glb`, `cutscene/models/<name>.glb` | A frame hierarchy, optionally skinned (9.3) |
| `textureSet` | model-less TXDs | `ui/...`, `textures/...` | no glb: a folder of PNG files with `asset.json` (13.4) |

- A glb anywhere below a category folder is an asset of its type:
  subfolders are free (`objects/<ide file>/`, `vehicles/my-pack/`), and
  `vehicles/upgrades/` is the upgrade parts' folder, not a vehicle's. The
  model name is the file name (2.3).
- Below `objects/` the keys of the data decide: `timeOn` or `timeOff` make a
  `timedObject`, `animationBlock` an `animatedObject`, `drawDistance` an
  `object`, and data with none of them is a `clump`. `cutscene/models/` holds
  clumps only.
- A glb outside the category folders (`plants/`, 9.2) is a plain file of
  the content, not an asset.
- The glb holds everything of the asset: the model, its data (section 4)
  and its textures, embedded as PNG images, each with the DDS made from it
  (13.1). Images several assets share stay PNG files under `textures/` that
  the glbs name by `uri`. Images no material samples (weapon HUD icons, a
  ped's `head8bit`) are embedded too and join the model's dictionary (13.3).

Other content that is plain files:

| Path | Content |
| --- | --- |
| `textures/shared/<txd>/<texture>.png` | Textures of an object texture dictionary that several glbs name by uri (9.2) |
| `textures/shared/vehicle/<name>.png` | The shared vehicle textures (vehicle.txd), a texture folder (13.4) |
| `clothes/textures/<txd>/<texture>.png` | Clothes texture dictionaries (8.2) |
| `plants/<name>.glb` | The grass models the game scatters over the ground (atomic models as 9.2, textures from `textures/grass/`) |
| `maps/default.dat`, `maps/gta.dat`, `maps/streaming.json` | The level files and the registration order (section 14) |
| `maps/.../*.ide`, `maps/.../*.ipl`, `maps/coll/*.col` | Object type, map and loaded-at-start collision files the level files name (section 14) |
| `collision/*.col`, `paths/nodes*.dat`, `recordings/*.rrr`, `scripts/*.scm` | Streamed data in the game's own formats |
| `cutscene/<name>/<name>.cut`, `.dat` | Cutscene files in the game's text format |
| `data/effects.fxp` | Native FX project, copied byte-for-byte by `convert-data`; replace the whole file in a folder or ZIP mod |
| `data/<path>` | Remaining native data, copied unchanged; read-only CFileMgr opens resolve whole-file folder/ZIP overrides (section 1) |
| `text/<language>.gxt` | Native complete GXT language file; copied unchanged and replaced whole through folder/ZIP layers (section 1) |

`validate` does not parse the native FX project grammar. Use a well-formed
game FX project and test its systems in-game; invalid FX text can fail in
the game's native parser. Conversion preserves line endings and bytes.

## 4. Asset data

The data of an asset is the `extras.gtasa` object of its glb's root node
(5.3), beside the root's node keys (`role`, `collisionBounds`, `floatKeys`,
6.1). In Blender it is the root object's custom property `gtasa`, which the
add-on edits in its panel (15.2). The schema defines the data of each type
as `$defs/<type>` (`#/$defs/vehicle`, ...) with every key, its range and the
vanilla values; this section gives the overview.

A glb in which no node has `role: root` carries no data and is not loaded;
validate reports it as an error. The stock Blender exporter drops every
`extras.gtasa` unless Include > Custom Properties is on; the add-on's
exporter always writes them.

### 4.1 Keys of every type

| Key | Meaning |
| --- | --- |
| `legacyId` | The vanilla model ID (written by the converter); on a new path a requested ID. |
| `basedOn` | Asset path of an existing asset whose engine behaviour a new model copies (vehicles: 7.7). |
| `textureDictionary` | Texture dictionary the model uses (objects and weapons); shared by every model that names it. |
| `textures` | Settings of the images no material samples (13.3). |

### 4.2 Keys by type

| Type | Keys |
| --- | --- |
| `vehicle` | `vehicleType`, `gameName`, `vehicleClass`, `frequency`, `animationBlock`, `legacyFlags`, `extraRules`, `wheels`, `colors`, `upgrades` (7.4), `handling` (7.7) |
| `ped` | `pedType`, `statType`, `animGroup`, `carsCanDrive`, `flags`, `animationBlock`, `radio`, `voice`; `loadedByName` for special characters (9.3) |
| `weapon` | `drawDistance`, `animationBlock` |
| `object` | `drawDistance`, `flags`, `legacyFlags` |
| `upgrade` | `drawDistance`, `flags`, `legacyFlags`, `slot`, `vehicles`, `linkedUpgrade`, `wheelSets`, `shop` (7.4) |
| `timedObject` | `drawDistance`, `flags`, `legacyFlags`, `timeOn`, `timeOff` |
| `animatedObject` | `drawDistance`, `flags`, `legacyFlags`, `animationBlock` |
| `clump` | `loadedByName` for cutscene models (9.3) |
| `clothing` | `clothes` (informative) |
| `animationLibrary` | `preload`, `cutscene` |

Informative keys the game does not use: `lodModel` (the IDE file's LOD
model of an object), `timePair`, `animation`, `race`, `clothes`.

`flags` names the IDE flag bits the model type reads; `legacyFlags` holds
the other bits of the IDE flags column as one integer (a bit the type reads
without a known meaning, such as 0x20 of animated objects, or one no loader
reads), so the game gets the IDE value unchanged; a bit a name of `flags`
covers for the type is an error there. `drawDistance` takes any value the
IDE holds.

Example (the root node of `vehicles/infernus.glb`, shortened):

```json
{
  "name": "infernus",
  "children": [1, 2, 3],
  "extras": {
    "gtasa": {
      "role": "root",
      "legacyId": 411,
      "vehicleType": "automobile",
      "gameName": "INFERNU",
      "animationBlock": null,
      "vehicleClass": "executive",
      "frequency": 5,
      "colors": [[12, 1], [64, 1], [123, 1]],
      "handling": {
        "legacyName": "INFERNUS", "mass": 1400.0, "turnMass": 2725.3
      }
    }
  }
}
```

The shortened `handling` is for illustration; complete data has every car
handling key.

The game reads the data from the glb's JSON chunk alone when it starts and
keeps it in `cache/index.bin` with the file's size and time, so a changed glb
is read again and an unchanged one is not opened.

## 5. glb conventions

### 5.1 Container

- glTF 2.0 binary (`.glb`) with embedded buffers. Images may be embedded or
  referenced by a relative `uri` (13.1).
- Supported extensions: `KHR_lights_punctual`, `KHR_materials_variants`,
  `KHR_texture_transform`, `KHR_mesh_quantization`, `MSFT_texture_dds`
  (read: the DDS of a texture's PNG, 13.1), `KHR_texture_basisu`,
  `KHR_materials_emissive_strength` (read, 5.9). Any other extension in
  `extensionsRequired` rejects the file; Draco and meshopt compression are not
  supported.
- GTA data lives in `extras.gtasa` on nodes, meshes, materials, animations
  and animation samplers (section 6); the root node's holds the asset data
  (section 4). In Blender this is the custom property `gtasa`. Extras on
  images, textures, samplers and texture references are never read (Blender
  drops them).

### 5.2 Axes and units

- glTF is Y-up; the game is Z-up: GTA (x, y, z) = glTF (x, -z, y). Blender
  shows GTA axes, and its exporter converts.
- 1 unit = 1 metre, time in seconds.
- Every vector inside `extras.gtasa` is in GTA axes.
- A frame keeps its node's whole transform relative to its parent frame:
  translation, rotation, scale, shear and mirroring, as a DFF frame does. A
  mesh node that is not a frame takes the transforms between it and its
  frame into its vertices; normals follow the inverse transpose, and a
  mirroring transform reverses the faces.
- Where the engine rebuilds or drops a frame's matrix, the frame keeps its
  position and rotation, and its scale and shear go where the table says. A
  transform within 0.1 % of a rotation (float noise) stays as it is. The
  validator warns for every scaled, sheared or mirrored node this concerns.

| Frame | What the engine does | Scale and shear |
| --- | --- | --- |
| Vehicle part (the pivot, 7.1) | Turns moving parts by writing a rotation into their frame (`CVehicle::SetComponentRotation`, the wheel update) | Baked into the part's meshes |
| Mesh of a damageable part or of the main wheel | Moves the mesh onto the part frame and drops its own frame (`CVehicleModelInfo::PreprocessHierarchy`) | Baked into the mesh with its whole transform (7.1) |
| Vehicle upgrade mount | Reads only its position and rotation (`CVehicleModelInfo::PreprocessHierarchy`) | Dropped |
| Frame of an animated object | Writes the animation's rotation and position into every frame while it plays, which is always (`FrameUpdateCallBackNonSkinned`) | Baked into the frame's meshes |
| Ped or clothing joint | Builds bone matrices from animation rotations and positions (`FrameUpdateCallBackSkinned`) | Dropped |

- Objects, timed objects and upgrade parts are one model each, without
  frames: the engine gives the model a frame of its own
  (`CFileLoader::SetRelatedModelInfoCB`), so every transform below the root
  is baked into it (9.2).
- Every other frame keeps all of it: vehicle frames other than part pivots
  and mounts (members of parts that are not collapsed, role-less frames,
  extras, dummies), weapons, clumps, named clumps and cutscene models. A
  cutscene animation that plays on such a frame replaces its rotation and
  scale, as it does with the DFF.
- RenderWare marks a frame matrix orthonormal only when it is, as it does
  when it reads a DFF.
- Transforms are taken as stored. A frame whose parent frame is its node's
  parent gets the node's local transform bit for bit (the axis change only
  moves and negates elements), and a mesh on its own frame keeps its
  vertices bit for bit; transforms between nodes further apart are the
  products of the local transforms between them. The converter writes every
  node of a model file as a `matrix`, which glTF allows on nodes no animation
  of the file targets, so vanilla frame matrices come back exactly.

### 5.3 Root and hierarchy

- Exactly one node has `extras.gtasa.role = "root"`; its `extras.gtasa`
  also holds the asset data (section 4). Transforms are taken relative to
  it; its own transform is ignored. Wrapper nodes above it (Blender adds an
  armature node) are dropped.
- The model is the root's subtree plus, for skinned models, the skinned
  meshes and the joints of their skins. Other nodes with a mesh, GTA data or a
  light are ignored (warning).
- The node graph is the frame tree: every node below the root is an engine
  frame named after the node, and a node's mesh is an atomic on that frame.
  `extras.gtasa` gives a node its GTA meaning; it never decides whether the
  node is a frame. The exceptions, by type:

| Node | Vehicle | Weapon, animated object, clump | Named clump, skinned clump | Object, timed object |
| --- | --- | --- | --- | --- |
| Root | Root frame, named after the model | Root frame (weapons: named after the model) | Root frame (unnamed) | The model |
| Other node | Frame (7.1) | Frame | Frame | Merged into the model |
| Mesh node below a dummy, mount or extra | Mesh of that frame | - | - | - |
| Mesh node without skin, children or `extras.gtasa` below a joint | - | - | Mesh of the joint's frame | - |
| Skinned mesh node | - | - | Skinned mesh of its nearest frame | - |
| `collision`, `effect`, `corona`, `role: breakable` | Data, never a frame | same | same | same |

  The mesh-only node below a joint is how Blender stores a mesh parented to
  a bone, and how the converter stores the atomics of a joint. Such a node
  with `extras.gtasa`, even an empty object, is a frame of its own instead;
  the converter writes the empty object on a DFF frame of that shape, and
  validate notes (with `--verbose`) each node it reads as a joint's mesh.
  Peds and clothes use only the root and the joints as frames.
- A data node is never drawn. `role: breakable` works on `object` and
  `timedObject` models only (9.2); on any clump the node is ignored, neither
  frame nor mesh, and validate warns.
- A frame holds the atomics of the meshes that land on it. A converted clump
  frame with two atomics in the DFF keeps the second on a child frame named
  `<frame>_mesh<n>` at identity, since a glTF node holds one mesh (a note
  says so; no vanilla model has one).
- `state` and `lod` are inherited: a node without them takes the value of
  its nearest ancestor that sets them, up to the nearest role node.
- Frames are created depth first in child order. RwFrameAddChild puts each
  frame first among its siblings, as the DFF reader does with its frame
  list, so the frames of a parent keep the order its node lists them in.
- Atomics are added to the clump in the order of their mesh nodes in the
  glTF `nodes` array, the order RpClumpRender and RpClumpForAllAtomics
  follow; the converter writes the mesh nodes in the DFF's atomic order.
  Atomic models (objects, timed objects, upgrade parts) merge their mesh
  nodes into one geometry in the same order.

### 5.4 Names

| Object | Engine name |
| --- | --- |
| Frame with a role | From the role tables (7.2, 9.1); the glTF name is free. |
| Ped joint | The vanilla bone name of its `boneId` (8.1); the glTF name is free. |
| Other frames | The glTF node name without Blender's `.001` suffix; vehicle frames add `_ok` or `_dam` and `_vlo` for the `state` and `lod` the name does not already read as. |
| Texture | The image name (embedded) or the file name without `.png` (uri), at most 31 characters, unique in the model. |

Frame names hold at most 23 characters, the engine's name field: the loader
rejects a model with a longer one (error), for every type. Vehicle frames
are named by rules the engine reads:

- The engine reads a vehicle frame name that holds `_dam` anywhere as
  damaged, else one that holds `_ok` as intact, and one that holds `_vlo` as
  low detail (`CVehicleModelInfo::HideDamagedAtomicCB`, 0x4C7720, and the
  render callbacks). The loader adds `_ok` or `_dam` for the node's `state`
  when the name reads as no state, and `_vlo` for `lod: vlo` when it does
  not read as low detail. A role-less name that reads as another state or
  lod than the node's is an error: set `state` and `lod` to match, or rename
  the node.
- A role-less vehicle frame whose name the engine would take for one of its
  own gets `~` in front (warning): a part, dummy, mount or extra name of the
  class and a name starting with `windscreen` without `renderPath: alpha`.
  The name stays the node's own, whatever its place in the file.

The game reads vehicle frame names only while it registers the model
(`CVehicleModelInfo::SetClump`, 0x4C95C0): the render callbacks test the
name of every atomic's frame (`_vlo`, `_dam`, `_ok`, the `windscreen` prefix
where the class's callback tests it, `moving_rotor`, `moving_rotor2`,
`boat_hi`), and `CClumpModelInfo::SetFrameIds` (0x4C5460) and
`PreprocessHierarchy` (0x4C8E60) look up each part, dummy, extra and mount
name of the class on the first frame of that name they meet, walking the
hierarchy depth first and each frame's children latest created first. No
other code reads a vehicle frame's name. So the game sees no difference
when a frame none of these lookups reaches has `~` in front. Of two frames
of one name the converter gives the role to the one the lookup meets first,
which in a DFF is the later one of a parent's children, and the other gets
`~`. A vanilla frame name that holds `_ok`, `_dam` or `_vlo` gives its node
the `state` and `lod` the engine reads from it; the node name drops the
trailing suffixes only where the loader adds them back, so every frame
keeps its vanilla name (`door_lf_ok` is node `door_lf` with `state: ok`,
`boot_ok_dam` stays `boot_ok_dam` with `state: damaged`).

### 5.5 Vertex data

| glTF | Use |
| --- | --- |
| `POSITION` | Required. |
| `NORMAL` | Used unless the mesh sets `normals: false` (prelit-only geometry). |
| `TEXCOORD_0` .. `TEXCOORD_7` | UV sets, as many as the geometry stores (a RenderWare geometry holds eight). Vehicles use the second for the environment map, MatFX dual textures for the second texture. `TEXCOORD_8` and later are ignored (warning). |
| `COLOR_0` | Day vertex colours (prelight), linear, 16-bit or float. 8-bit colours are an error (5.7). |
| `_NIGHT_COLOR` | Night vertex colours of buildings, same format. |
| `COLOR_1` and later | Ignored (warning). |
| `TANGENT` | Used for normal-mapped PBR materials (5.9). |
| `JOINTS_0`, `WEIGHTS_0` | Skinning, at most 4 influences per vertex. |
| `_VERTEX_ID` | Clothing only: the vanilla vertex index (8.2). |
| Morph targets | Ignored (warning). |

- One mesh is one engine geometry, at most 65535 vertices: one vertex per
  glTF vertex, as stored, equal ones included; primitives that read the same
  accessors share their vertices. Triangles, strips or fans only.
- Render-mesh positions must be readable and finite after their node
  transforms are baked. NaN, infinity and transform overflow reject the
  mesh; validate names the mesh, primitive and vertex.
- Each primitive is one engine mesh (RpMesh) with its material, in primitive
  order, which is the order the engine draws them in; its indices are kept
  as stored. When every primitive of the mesh is a `TRIANGLE_STRIP`, the
  geometry is a triangle strip geometry and its meshes are the strips, as a
  DFF's Bin Mesh PLG holds them, degenerate joints included. Otherwise every
  mesh is a triangle list: a strip becomes the list of its triangles in
  strip order with glTF's corner order and without its degenerate joints, a
  fan the list of its triangles. A primitive without a triangle gets no
  mesh. The converter writes the DFF's meshes as they are, so the engine
  draws the same triangles in the same order.
- The geometry's triangle list (RpGeometry triangles, which no game code
  reads; the pipelines draw the meshes) is the triangles of the meshes in
  order. A DFF's own list may hold degenerate triangles or another order.
- The material list holds one material per primitive, in primitive order,
  or in the order `materialSlots` gives (6.2); a converted mesh whose DFF
  draws its materials in another order than it lists them sets it.
- A double-sided face pair that shares its vertices is two triangles on the
  same vertices. Blender keeps only one face per set of vertices, so the
  add-on's import gives the second face copies of the vertices (15.3).

### 5.6 Materials

| glTF | Use |
| --- | --- |
| `baseColorFactor` | Material colour; alpha below 1 draws the material in the alpha pass. |
| `baseColorTexture` | The texture, UV set 0 or 1. |
| `alphaMode`, `alphaCutoff` | Not read: texture alpha comes from the image, material alpha from the factor. |
| `doubleSided` | Not read; backface culling is the game's. |
| `metallicFactor`, `roughnessFactor`, `metallicRoughnessTexture`, `normalTexture`, `occlusionTexture`, `emissiveFactor`, `emissiveTexture`, `KHR_materials_emissive_strength` | PBR shading (5.9). Metallic 0 and roughness 1 without textures is the stock look. |
| `extras.gtasa` | Vehicle paint, lamps, plates, reflections, texture hints, collision surface (6.4). |

### 5.7 Colour space

glTF colours are linear. The game stores sRGB bytes, so the loader converts
`baseColorFactor`, `COLOR_0`, `_NIGHT_COLOR` and light colours back to sRGB
bytes; alpha is never converted. The conversion is exact for every byte when
colours are stored as float or normalized 16-bit values. The add-on imports
day colours directly into float attributes, bypassing Blender's byte colour
storage. 8-bit vertex colours lose up to 13 sRGB steps near black and
are rejected; in Blender use "Color" (float) attributes, not "Byte Color".
For imported models with retained vertex identities, the add-on can write
agreeing day-colour edits into a shared float or normalized 16-bit
`COLOR_0` stream without rebuilding other streams. RGB keeps opaque alpha;
RGBA also stores authored alpha. A baseline export guards the remaining
scene data. Colour seams, new streams and night-colour edits use ordinary
Blender export; compare those results with `ResourceConverter verify`.
Overlapping accessor storage and sparse companion accessors also use the
ordinary export path, so colour edits cannot overwrite another stream.
The conversion is the exact sRGB curve, also where the PBR shaders (5.9)
take texture, vertex and light colours into linear light and encode their
result, and where mip levels of colour textures are averaged (13.2).

### 5.8 Texture sampling

| Sampler | Engine filter |
| --- | --- |
| `minFilter` present | The RW filter mode that samples the same way (below) |
| only `magFilter` `NEAREST` | Point, with mipmaps when the texture has them |
| otherwise | Linear, with mipmaps when the texture has them |

The game's Direct3D 9 driver samples each RW filter mode with a fixed
minification and magnification filter and mip filter
(`RwD3D9SetTexture`, 0x7FDE70, from its table at 0x884950); `minFilter`
names that pair, and the converter writes `magFilter` `NEAREST` for the
point modes:

| RW filter mode | Within a level, between levels | `minFilter` | `magFilter` |
| --- | --- | --- | --- |
| 1 `nearest` | point, none | `NEAREST` | `NEAREST` |
| 2 `linear` | linear, none | `LINEAR` | `LINEAR` |
| 3 `mipNearest` | point, point | `NEAREST_MIPMAP_NEAREST` | `NEAREST` |
| 4 `mipLinear` | linear, point | `LINEAR_MIPMAP_NEAREST` | `LINEAR` |
| 5 `linearMipNearest` | point, linear | `NEAREST_MIPMAP_LINEAR` | `NEAREST` |
| 6 `linearMipLinear` | linear, linear | `LINEAR_MIPMAP_LINEAR` | `LINEAR` |

- `wrapS`/`wrapT`: `REPEAT` (default), `MIRRORED_REPEAT`, `CLAMP_TO_EDGE`.
- On a texture without mipmaps the mip modes sample like the plain ones, so
  Blender's Closest (`NEAREST_MIPMAP_NEAREST`) looks like point sampling.
- An image takes the sampler of its first use: the first material that uses
  it and, within it, the first of `baseColorTexture`,
  `metallicRoughnessTexture`, `normalTexture`, `occlusionTexture` and
  `emissiveTexture`, then of the texture names of `envMap`, `specular`,
  `dualTexture` and `bumpMap` (6.4). The Blender add-on restores the
  sampler of that use only (15.1). A texture hint's
  `filterMode`, `addressU` and `addressV` (13.2) replace the sampler's
  values: the converter writes them for the values glTF cannot name (filter
  0 or past 6, addressing none and border) and for images used only as an
  environment map, specular or MatFX texture (6.4), which have no sampler.
  Without them such an image is linear with repeat.
- Whether a texture has mipmaps comes from its texture hint (13.2), not from
  the sampler.

### 5.9 PBR materials

A material with a metallic-roughness, normal or occlusion texture, an
emissive factor above 0, or metallic other than 0 or roughness other than 1
is drawn with the Resource System's own shaders: Lambert diffuse and GGX
specular, the game's lights, the material's environment map (else the shared
vehicle reflection texture) as image-based light, occlusion, emission and the
game's fog. Every other material keeps the stock look.

- Normal maps are tangent-space, glTF convention (green up). `TANGENT` is used
  when every vertex has one, else tangents are computed.
- Occlusion is read from the red channel, metallic from blue, roughness from
  green (glTF).
- An emissive texture needs an emissive factor to emit.
- Paint colours, remaps and plates still apply to PBR materials.
- Lamp materials (`light`) are never PBR.

## 6. `extras.gtasa` vocabulary

Full types, ranges and defaults are in `gtasa-extras.schema.json`. Unknown
keys are ignored with a warning; on the root of an asset they are errors,
since a misspelt key of the data changes what the game loads (section 4).
Keys starting with `gltf2_` are Blender's.

### 6.1 Node keys

| Key | Values | Meaning |
| --- | --- | --- |
| `role` | see 7.2, 9.1 | What the node is: `root`, a vehicle part, `dummy`, `extra`, `upgradeMount`, a weapon role, `breakable`. |
| `side` | `lf rf lm rm lr rr front rear left right` | Which of a paired part. |
| `index` | 1-6 | misc a-e, extra 1-6, propeller 1-2, train wheel 1-3. |
| `state` | `ok`, `damaged` | Intact and damaged versions (vehicles); damaged mesh (objects). |
| `lod` | `vlo` | Low-detail version drawn far away (vehicles). |
| `motion` | `static`, `moving` | Rotor and propeller mesh pair. |
| `renderPath` | `alpha` | Draw in the alpha-sorted pass (vehicles). |
| `dummy` | 7.3 | With `role: dummy`: which position. |
| `upgradeSlot` | 7.4 | With `role: upgradeMount`: which mount. |
| `boneId` | 6.3 | Skeleton joint. |
| `bodyShape` | `normal fat ripped` | Clothing mesh (8.2). |
| `breakable` | `{positionRule}` | With `role: breakable`: breakable object fragments. |
| `collisionBounds` | `{min, max, center, radius}` | Root only: collision bounds; computed when absent. |
| `floatKeys` | `true` | Root of an animation library only: the game gets the keys as floats and cuts them to 16 bits itself (12.4). |
| `corona` | 10 | On a node with a light: a 2dfx light. |
| `effect` | 10 | On an empty node: a 2dfx effect. |
| `collision` | 11 | A collision shape. |

`effect`, `corona`, `collision` and `role` exclude each other.

### 6.2 Mesh keys

| Key | Default | Meaning |
| --- | --- | --- |
| `normals` | true | false: drop `NORMAL` (prelit-only geometry). |
| `lit` | true | false: dynamic lights do not light the geometry. |
| `pipeline` | `default` | `building`, `buildingDayNight` or `vehicle` render pipeline; `default` lets the game decide as for a model without pipeline data (vehicles: vehicle pipeline; other models: the plain pipeline, lit like dynamic objects). Peds and clothes ignore it. |
| `materialSlots` | primitive order | The material list position of each primitive's material, one entry per primitive, each position once (5.5); anything else rejects the mesh. An empty list uses the default. |
| `usedJoints` | every weighted joint, ascending | Skinned meshes: the skin's used-bone list as indices into the skin's joints (6.3). An empty list uses the default. |

### 6.3 Joints

| Model | `boneId` |
| --- | --- |
| Ped | Exactly the 32 bones of 8.1. |
| Clothing | Any bone tag, each once (8.2). |
| Named clump, cutscene model | The model's own bone tags, -1 for a frame without tag. |
| Animation library | The ped bones plus the animation-only bones 9-20, 27-30, 38-40, 100, 101, 5001-5021. |

Joints also keep what the DFF stores beside the matrices glTF holds:

| Key | Default | Meaning |
| --- | --- | --- |
| `inverseBindWords` | [0, 0, 0, 0] | The flag word and the three pad words of the joint's inverse bind matrix (peds, named and skinned clumps). The engine reads the flag word when it inverts the matrix (`RwMatrixInvert` in the bone position table, 0x735360): 0x20000 makes it take the matrix as identity, 0x3 as orthonormal; the pad words hold whatever the exporter left there. |
| `hierarchyFlags` | 0 | On the joint that carries the HAnim hierarchy: its flags. |
| `keyFrameSize` | 36 | On the joint that carries the HAnim hierarchy: its key frame size. |

The loader rejects values the engine cannot run, and validate reports them:

- `keyFrameSize` other than 36: the HAnim plugin's only key frames are 36
  bytes, and the engine sizes and steps through the hierarchy's frames by
  the stored value, which the game's animation code fills.
- `hierarchyFlags` with a bit other than 0x1000, 0x2000 and 0x4000: 0x2
  leaves the hierarchy without bone matrices, which the engine then writes
  through a null pointer; 0x1 marks a sub-hierarchy, whose arrays the engine
  never frees; RW defines no other bit. The game sets the flags of a skinned
  clump to 0x3000 when it registers the model.
- An `inverseBindWords` flag word with a bit other than 0x1, 0x2 and 0x20000,
  the RwMatrix flags RW defines.

- glTF allows one non-zero weight per joint and vertex, so a vertex that
  lists one bone twice in a DFF is stored with the sum of the two weights,
  which gives the same linear skinning contributions (converter note).
  The game subsequently normalises weights when registering the clump.
  Merging slots before this floating-point calculation can change the low
  bits of the resulting weights; runtime weight hashes need not be exact
  even when the stored per-bone sums are exact.
- Each skinned vertex needs four finite, non-negative weights with at least
  one positive weight. Missing weight entries, all-zero weights, negative
  weights and non-finite values reject the skin. Positive stored weights
  are preserved without renormalising their sum in the loader's stream.
- `JOINTS_0` indices must fit in the engine's unsigned byte and name joints
  within the skin, including influences with zero weight. Larger 16-bit
  indices are rejected before conversion to bytes; they are never wrapped.
- The skin's used-bone list holds every joint with a non-zero weight, in
  ascending order, unless the mesh sets `usedJoints`: then the list is those
  joints in that order, each at most once, every joint with a non-zero
  weight among them (anything else rejects the mesh). The converter writes
  it when the DFF lists the bones in another order or lists a bone without
  weight, as four vanilla objects and one ped do.
- Clothing items keep neither the words nor the header: the clothes builder
  skins with the player's matrices (`CClothesBuilder::CreateSkinnedClump`,
  0x5A69D0), and the converter notes words it drops.

### 6.4 Material keys

| Key | Values | Meaning |
| --- | --- | --- |
| `paint` | `primary secondary tertiary quaternary` | Vehicle paint slot: the colour comes from the vehicle's colour combination. |
| `light` | `headlightLeft headlightRight tailLightLeft tailLightRight` | Lamp lens that lights up with that lamp; its texture is the shared lamp texture. |
| `plate` | bool | Number plate text surface. |
| `plateBack` | bool | Regional plate background. |
| `remap` | bool | Paintjob placeholder (7.5). |
| `dirt` | bool | Dirt texture (needs a dirt fix such as SilentPatch). |
| `tagLayer` | bool | Graffiti tag layer of tag objects. |
| `surfaceProperties` | `{ambient, diffuse, specular}` | Engine surface factors, default 1. |
| `envMap` | `{mode, texture, coefficient, framebufferAlpha, scale, transScale, shininess}` | Environment reflection. `mode` is required: `wave` (scrolling shine) or `camera` (camera-relative shine). `texture` names an image of the glb, or a file by uri; without it vehicles use a plain white texture. `scale`, `transScale` and `shininess` default to the game's values [1, 1], [1, 1] and 1. |
| `reflection` | `{scale, transScale, shininess}` | Reflection values of a material without `envMap` (kept for vanilla data). |
| `specular` | `{factor, texture}` | Vehicle specular highlight, as stored: a factor of 0 or no texture included. The plugin's stream reader (0x5D9880) keeps the data only with a factor other than 0 and a texture `RwTextureRead` finds; the loader hands the values to that reader, and validate notes a factor of 0 and warns about a factor without a texture. |
| `dualTexture` | `{texture, sourceBlend, destinationBlend}` | MatFX dual texture: a second texture drawn with UV set 1, RW blend functions as numbers. |
| `bumpMap` | `{coefficient, texture, bumpedTexture}` | MatFX bump map; with `envMap` the MatFX bump environment map. |
| `uvAnimations` | up to 8 `{name, slot, duration, keys[{time, uv[6]}]}` | UV animations of the material; `slot` (0-7) is the plugin slot, default the position. A slot plays one animation, as the UV Animation PLG names one per slot: a second entry for a slot is an error, and the loader keeps the first. An entry without `keys` is a name only, as a DFF that names an animation its dictionary does not hold: the engine's reader then makes a placeholder of that name with two identity keys over one second (0x7CBE00), and the loader asks it for the same. |
| `textureHints` | per slot `{compression, rasterFormat, mipmaps, filterMode, addressU, addressV}` | Runtime texture format and sampling (13.2); slots `baseColor`, `envMap`, `specular`, `dualTexture`, `bumpMap`, `bumpedTexture`, `metallicRoughness`, `normal`, `occlusion`, `emissive`. |
| `legacyColor` | `[r, g, b]` bytes | Informative: the colour a vanilla paint or lamp material stored. |
| `breakableColor` | `[r, g, b]` floats | Breakable fragment colour as stored, when it is not a whole byte / 255. |
| `surface` | surfinfo.dat name | Collision material (11). |
| `lighting` | `{day, night}` 0-15 | Collision face brightness (11). |

`paint` and `light` exclude each other. A material with `surface` is a
collision material and has no render keys. The paint base colour in the file
is a preview only; the game gets the slot's colour, and `legacyColor` keeps
the vanilla bytes. `dualTexture` excludes `envMap` and `bumpMap`, as MatFX
has no such combination. A texture name in `envMap`, `specular`,
`dualTexture` or `bumpMap` that no image of the glb has is looked up in the
model's dictionaries by name; vanilla names no dictionary holds are kept,
and the game finds no texture for them, as for the DFF. A uri there names a
file (13.1), not an image of the same name: an image of the glb takes the
reference only when it names that file by uri.

UV animation names hold at most 31 UTF-8 bytes without embedded NUL;
validate checks the native byte limit in addition to the schema's character
limit. A name-only entry with an empty name attaches no animation but still
reserves its slot, so later entries cannot take it.

UV animation `interpolation` is `parameter` (default) or `linear`, matching
the RenderWare interpolator. Parameter `uv` values are
`[theta,scaleU,scaleV,skew,offsetU,offsetV]`, with theta in radians and
identity `[0,1,1,0,0,0]`. Linear values are `[a,b,c,d,tx,ty]`, with identity
`[1,0,0,1,0,0]`. The converter records original linear interpolation; earlier
files without the field keep parameter playback. Reconvert original linear
animations with the current converter to recover their type.
Opening keys at time zero determine the animated node count; later keys
follow the key that many positions earlier. Preserve their order and channel
layout. Name-only placeholders use the engine's built-in identity animation.

Inline animations require at least two keys per node. There must be one
opening zero-time key per node (one to eight nodes), followed by keys in
nondecreasing time order after conversion to 32-bit floats. Repeated times
are preserved, as in original game animations. Duration must remain finite
and at least 0.001 seconds as a 32-bit float; when
omitted it is the last key time. UV values must also fit finite 32-bit floats.
Validate rejects unsafe animations; the loader ignores their animation and
keeps the material static. The converter rejects original predecessor chains
that cannot be represented by this node stride rather than changing them.

### 6.5 Animation keys

| Where | Key | Default | Meaning |
| --- | --- | --- | --- |
| animation sampler | `start` | 0 | Time of the sequence's first key in the original clip (12.3). |
| animation sampler | `storedTimes` | none | `[index, seconds]` of keys whose time is not `start` plus the input time (12.3). |
| animation sampler | `storedValues` | none | `[index, x, y, z(, w)]` of keys whose value the output cannot hold (12.3). |
| animation | `compressed` | true | false: keep the clip in full precision (12.4). |

## 7. Vehicles

### 7.1 Parts and members

- The data's `vehicleType` selects the class table (7.2); a role not in it
  is an error.
- A part is identified by `role`, `side`, `index`, `motion`, `dummy` and
  `upgradeSlot`. One part may have several role nodes that differ in `state`
  and `lod` (for example the chassis and its low-detail version); two role
  nodes with the same part, `state` and `lod` are an error.
- The pivot is the part's role node without `state` and `lod`, else the one
  with `state: ok`, else the first. It places the part (door hinge, wheel
  centre) with its position and rotation; its scale goes into the part's
  meshes (5.2). The part's other role nodes must sit at the pivot within
  1 mm and 0.01 degrees (warning otherwise).
- Every mesh below a part's role nodes, down to the next role node, is a
  member of the part. Each member stays a separate mesh with its own frame;
  members are not merged. `state` and `lod` on a member choose its version:

| `state` | `lod` | Shown |
| --- | --- | --- |
| none | none | always |
| `ok` | none | while the part is intact |
| `damaged` | none | after the part is damaged; a part is damageable only with both `ok` and `damaged` members |
| any | `vlo` | beyond the vehicle's detail distance |

- `renderPath: alpha` draws a member in the alpha-sorted pass (default and
  helicopter render paths only; no effect on planes, boats and trains).
- Damageable parts (column D of 7.2) and the main wheel move all their
  members to the pivot when the vehicle is built, so their members follow
  the pivot exactly and their transforms go into their meshes; other parts
  keep each member's own transform, scale included.
- Main wheel (M): its first mesh in node order is the wheel model the game
  copies onto every other wheel of the class table
  (`CVehicleModelInfo::PreprocessHierarchy`), twice on every wheel but rf and
  lf when the handling sets `doubleRwheels`. Classes built on the automobile
  set each wheel's rotation every frame and turn the left wheels half a turn
  about the vertical axis (`CAutomobile::UpdateWheelMatrix`, 0x6AA290);
  trains keep the wheel frame's rotation. Other meshes on the main wheel are
  drawn on that wheel only; meshes on other wheels are drawn in addition to
  the copy. Bikes and BMX draw each wheel's own meshes.
- Extras: `role: extra`, `index` 1-6, at most 6; `extraRules` in
  the data refer to these indices. All meshes of one extra form one
  model. The game puts an extra on the chassis frame (frame ID 1), or the
  root for boats, trains, trailers and RC helicopters and planes, with its
  frame matrix (`CVehicleModelInfo::CreateInstance`); the loader gives it
  its place relative to that frame, so a converted extra is a child of the
  chassis node with its DFF matrix. The game takes the frames named
  `extra1` to `extra6` in that order into its extra slots
  (`CVehicleModelInfo::PreprocessHierarchy`) and reads no other name of
  them, so the index is the slot: a DFF's `extra1`, `extra2` and `extra4`
  are indices 1, 2 and 3.
- Dummies (7.3) are positions, not drawn. A dummy at exactly (0, 0, 0) counts
  as absent.
- Door count, passenger count and component behaviour come from the roles;
  they are not authored.
- Effects and lights (section 10) on a vehicle are attached to the body and do
  not follow moving parts. A vehicle takes every effect type, as its DFF
  does, and the game treats them as on any model (section 10): lights, sun
  glare and particles follow the vehicle; an entrance or escalator is placed
  once where the vehicle is created; a road sign is drawn at its position
  read as world coordinates; attractors, interiors, trigger points and cover
  points are never used. The vanilla vehicles carry lights only. Validate
  warns about every type but lights, sun glare and particles.
- Collision is required and lives in the vehicle's glb (section 11).

The Blender add-on can attach ordinary meshes to an existing part pivot,
baking their transforms without changing world placement, and prepare
independent damaged copies for damageable parts. The copies initially match
the intact geometry; artists edit them. These tools use the existing
`state`/`lod` conventions and do not generate damage shapes or collision.

### 7.2 Role tables

`ResourceConverter describe-vehicle <vehicleType>` exposes these tables,
the class's dummy and mount entries and its extra-attachment rules as JSON.
The Blender component tool uses it to prepare correctly tagged empty
pivots and markers. It does not change the resource format or supply meshes.

Frame names are the engine names the loader gives the pivots. Column D:
damageable. M: main wheel. ID: the engine's component ID.

#### Automobile (`automobile`, IDE `car`)

| Role | Side / index | Pivot frame | ID | D |
| --- | --- | --- | --- | --- |
| chassis | | `chassis` | 1 | |
| wheel | rf (M), rm, rr, lf, lm, lr | `wheel_rf_dummy`, `wheel_rm_dummy`, `wheel_rb_dummy`, `wheel_lf_dummy`, `wheel_lm_dummy`, `wheel_lb_dummy`; mesh frame `wheel` | 2, 3, 4, 5, 6, 7 | |
| door | rf, rr, lf, lr | `door_rf_dummy`, `door_rr_dummy`, `door_lf_dummy`, `door_lr_dummy` | 8, 9, 10, 11 | yes |
| bumper | front, rear | `bump_front_dummy`, `bump_rear_dummy` | 12, 13 | yes |
| wing | rf, lf | `wing_rf_dummy`, `wing_lf_dummy` | 14, 15 | yes |
| bonnet | | `bonnet_dummy` | 16 | yes |
| boot | | `boot_dummy` | 17 | yes |
| windscreen | | `windscreen_dummy` | 18 | yes |
| exhaust | | `exhaust_ok` | 19 | yes |
| misc | 1-5 | `misc_a` .. `misc_e` | 20-24 | |

The wheel row reads: rf, rm, rr, lf, lm, lr in that order map to the six names
and IDs 2-7 (`rr` generates `wheel_rb_dummy`, `lr` generates `wheel_lb_dummy`).
The low-detail chassis is a `chassis` role node or member with `lod: vlo`.

#### Monster truck (`monsterTruck`, IDE `mtruck`)

IDs 1-18 as automobile (doors not swinging), then:

| Role | Side / index | Pivot frame | ID |
| --- | --- | --- | --- |
| transmission | front, rear | `transmission_f`, `transmission_r` | 19, 20 |
| loadbay | | `loadbay` | 21 |
| misc | 1 | `misc_a` | 22 |

#### Quad (`quad`)

Chassis, wheels and doors as monster truck (IDs 1-11), then:

| Role | Side / index | Pivot frame | ID |
| --- | --- | --- | --- |
| body | front, rear | `body_front_dummy`, `body_rear_dummy` | 12, 13 |
| suspension | rf, lf | `suspension_rf`, `suspension_lf` | 14, 15 |
| rearAxle | | `rear_axle` | 16 |
| handlebars | | `handlebars` | 17 |
| misc | 1, 2 | `misc_a`, `misc_b` | 18, 19 |

#### Helicopter (`heli`)

Chassis, wheels, doors as automobile (IDs 1-11), then:

| Role | Motion / index | Pivot frame | ID |
| --- | --- | --- | --- |
| mainRotor | static, moving | `static_rotor`, `moving_rotor` | 12, 13 |
| tailRotor | static, moving | `static_rotor2`, `moving_rotor2` | 14, 15 |
| rudder | | `rudder` | 16 |
| elevator | | `elevators` | 17 |
| misc | 1-4 | `misc_a` .. `misc_d` | 18-21 |

#### Plane (`plane`)

Chassis, wheels, doors as automobile (IDs 1-11), then:

| Role | Side / index / motion | Pivot frame | ID |
| --- | --- | --- | --- |
| propeller | 1 static, 1 moving, 2 static, 2 moving | `static_prop`, `moving_prop`, `static_prop2`, `moving_prop2` | 12, 13, 14, 15 |
| rudder | | `rudder` | 16 |
| elevator | left, right | `elevator_l`, `elevator_r` | 17, 18 |
| aileron | left, right | `aileron_l`, `aileron_r` | 19, 20 |
| gear | left, right | `gear_l`, `gear_r` | 21, 22 |
| misc | 1, 2 | `misc_a`, `misc_b` | 23, 24 |

#### Boat (`boat`)

| Role | Side / index / motion | Frame | ID |
| --- | --- | --- | --- |
| movingPart | | `boat_moving_hi` | 1 |
| windscreen | | `windscreen_hi_ok` | 2 |
| rudder | | `boat_rudder_hi` | 3 |
| flap | left, right | `boat_flap_left`, `boat_flap_right` | 4, 5 |
| rearFlap | left, right | `boat_rearflap_left`, `boat_rearflap_right` | 6, 7 |
| propeller | 1 static, 1 moving, 2 static, 2 moving | `static_prop`, `moving_prop`, `static_prop2`, `moving_prop2` | 8, 9, 10, 11 |
| hull | | `boat_hi` (boat hull render callback, no ID) | |

Boats have no chassis ID. Vanilla hulls are meshes named `boat` without a
role. Boats have `extra1`..`extra6` (role `extra`),
attached to the clump root.

#### Train (`train`)

| Role | Side / index | Pivot frame | ID |
| --- | --- | --- | --- |
| door | lf, rf | `door_lf_dummy`, `door_rf_dummy` | 1, 2 |
| wheel | rf 1 (M), rf 2, rf 3, rr 1-3, lf 1-3, lr 1-3 | `wheel_rf1_dummy` .. `wheel_rf3_dummy`, `wheel_rb1_dummy` .. `wheel_rb3_dummy`, `wheel_lf1_dummy` .. `wheel_lf3_dummy`, `wheel_lb1_dummy` .. `wheel_lb3_dummy`; mesh frame `wheel` | 3-5, 6-8, 9-11, 12-14 |
| bogie | front, rear | `bogie_front`, `bogie_rear` | 15, 16 |
| chassis | | `chassis` (no ID) | |

#### Bike (`bike`)

| Role | Side / index | Pivot frame | ID |
| --- | --- | --- | --- |
| chassis | | `chassis_dummy`, mesh frame `chassis` | 1 |
| forks | front, rear | `forks_front`, `forks_rear` | 2, 3 |
| wheel | front, rear | `wheel_front`, `wheel_rear` | 4, 5 |
| mudguard | | `mudguard` | 6 |
| handlebars | | `handlebars` | 7 |
| misc | 1, 2 | `misc_a`, `misc_b` | 8, 9 |

#### BMX (`bmx`)

| Role | Side | Pivot frame | ID |
| --- | --- | --- | --- |
| chassis | | `chassis_dummy`, mesh frame `chassis` | 1 |
| forks | front, rear | `forks_front`, `forks_rear` | 2, 3 |
| wheel | front, rear | `wheel_front`, `wheel_rear` | 4, 5 |
| handlebars | | `handlebars` | 6 |
| chainset | | `chainset` | 7 |
| pedal | right, left | `pedal_r`, `pedal_l` | 8, 9 |

#### Trailer (`trailer`)

IDs 1-19 as automobile (doors not swinging), then `misc` 1-3 = `misc_a` ..
`misc_c`, IDs 20-22.

#### RC helicopter and RC plane (`rcHeli`, `rcPlane`; unused in vanilla)

These are the engine's fake aircraft classes, not the ordinary `heli` and
`plane` classes used by the vanilla RC vehicles. The loader corrects the
original `f_heli` IDE parser's type value before reading vehicle lines. It
checks the dedicated branch's bytes and also accepts that exact correction
from an earlier plugin. If another patch changes this branch, the
correction is refused and `rcHeli` models may fail to load. Offline
validation cannot inspect patches in the running game.

| Class | Role | Frame | ID |
| --- | --- | --- | --- |
| rcHeli | chassis | `chassis_dummy` | 1 |
| rcHeli | mainRotor, tailRotor | `toprotor`, `backrotor` | 2, 3 |
| rcHeli | tail, topknot | `tail`, `topknot` | 4, 5 |
| rcHeli | skid left, right | `skid_left`, `skid_right` | 6, 7 |
| rcPlane | wheel front, rear | `wheel_front_dummy`, `wheel_rear_dummy` | 2, 3 |
| rcPlane | propeller | `propeller` | 4 |

### 7.3 Dummies

| `dummy` | Frame | Slot | Classes |
| --- | --- | --- | --- |
| headlights | `headlights` | 0 | all with the common block |
| taillights | `taillights` | 1 | common |
| headlights2 | `headlights2` | 2 | common |
| taillights2 | `taillights2` | 3 | common |
| pedFrontSeat | `ped_frontseat` | 4 (boat 0) | common, boat |
| pedBackSeat | `ped_backseat` | 5 | common |
| exhaust | `exhaust` | 6 | common |
| engine | `engine` | 7 | common |
| petrolCap | `petrolcap` | 8 | common |
| hookup | `hookup` | 9 | common except plane |
| pedArm | `ped_arm` | 10 | common except plane, bike, bmx |
| miscPosC | `miscpos_c` | 11 | common except plane, bike, bmx |
| miscPosD | `miscpos_d` | 12 | common except plane, bike, bmx |
| miscPosA | `miscpos_a` | 13 (bike, bmx 11) | common |
| miscPosB | `miscpos_b` | 14 (bike, bmx 12) | common |
| aileronPos, elevatorPos, rudderPos, wingtipPos | `aileron_pos`, `elevator_pos`, `rudder_pos`, `wingtip_pos` | 9, 10, 11, 12 | plane |
| barGrip | `bargrip` | 10 | bike, bmx |
| pedLeftEntry, pedMidEntry, pedRightEntry | `ped_left_entry`, `ped_mid_entry`, `ped_right_entry` | 9, 10, 11 | train (with common slots 0-7) |
| lightTailplane, lightLeft, lightRight | `light_tailplane`, `light_left`, `light_right` | 0, 1, 2 | rcPlane |

The common block applies to automobile, monster truck, quad, heli, plane
(slots 0-8 and 13-14), bike and bmx (0-9, 11-12), trailer.

### 7.4 Upgrade mounts and parts

Upgrade mounts (automobile only):

| `upgradeSlot` | `state` | Frame |
| --- | --- | --- |
| bonnet, bonnetLeft, bonnetRight | absent or ok / damaged | `ug_bonnet`, `ug_bonnet_left`, `ug_bonnet_right` / `ug_bonnet_dam`, `ug_bonnet_left_dam`, `ug_bonnet_right_dam` |
| spoiler | absent or ok / damaged | `ug_spoiler` / `ug_spoiler_dam` |
| lights | absent or ok / damaged | `ug_lights` / `ug_lights_dam` |
| wingLeft, wingRight, frontBullbar, backBullbar, roof, nitro | | `ug_wing_left`, `ug_wing_right`, `ug_frontbullbar`, `ug_backbullbar`, `ug_roof`, `ug_nitro` |

A mount belongs to its nearest ancestor part with a component ID, else to the
chassis; the upgrade moves with that part. The nitro bottle is drawn only
when a `nitro` mount exists. Meshes on a mount are ignored with a warning.

Upgrade parts are `upgrade` assets, `vehicles/upgrades/<model>.glb`: the
veh_mods.ide models that carmods.dat names. The game makes a model a part
only through carmods.dat (its link, mods and wheel lines, plus `hydralics`
and `stereo`), so a veh_mods.ide model it never names is an ordinary object;
the converter writes the two vanilla ones, the Slamvan bonnets
`bnt_lr_slv1` and `bnt_lr_slv2`, as `object` assets under
`objects/veh_mods/`. A part's glb is built as an object's (9.2): the
meshes merge into the part, the `state: damaged` ones into its damaged
version (with the `damageable` flag); `plate: true` marks a plate surface.
Their data replaces carmods.dat and the car mod lines of shopping.dat:

| Key | Meaning |
| --- | --- |
| `slot` | Where the part goes. A mount: `bonnet`, `bonnetLeft`, `bonnetRight`, `spoiler`, `wingLeft`, `wingRight`, `frontBullbar`, `backBullbar`, `lights`, `roof`, `nitro`; `hydraulics` and `stereo` (no mount). Or the vehicle part it replaces: `chassis`, `wheel`, `exhaust`, `frontBumper`, `rearBumper`, `miscA`, `miscB`, `miscC`. |
| `vehicles` | Asset paths of vehicles that take the part, besides those whose `upgrades` list names it. |
| `linkedUpgrade` | The part always fitted and removed with this one (left and right side skirts). Naming the pair on one part is enough. |
| `wheelSets` | `slot: wheel` only: `[{set, position}]`, the wheel sets 0-3 that list the wheel. A vehicle offers the set its `wheels.upgradeClass` names (vanilla: 0 generic, 1 street racer, 2 lowrider); wheels without `position` follow those with one. |
| `shop` | The mod garage entry: `price` (dollars before the garage's area multiplier), `garages` (`transfender`, `locoLowCo`, `wheelArchAngels`), and the name the menu shows: `nameTag` (a GXT key) or `name` (plain text; default the model name). |

A vehicle takes the parts its `upgrades` list names, in that order, then
the parts whose `vehicles` names it and its list does not, and every vehicle
that takes a part is offered the `hydraulics` and `stereo` parts too. A part
the list names twice is taken twice, as the game stores every carmods.dat
entry (vanilla Buffalo and Jester list `nto_b_s` twice). A garage lists a
part for the player's vehicle when the vehicle takes it (wheels: when they
are in the vehicle's wheel set) and the part's `shop.garages` names that
garage. A list that names only the `hydraulics` and `stereo` parts gives
the vehicle just those two.

The converter reads carmods.dat as `CVehicleModelInfo::LoadVehicleUpgrades`
(0x5B65A0) does. A section word (`link`, `mods`, `wheel`, compared case
sensitively with the start of the line) counts only outside a section, a
line starting with `end` closes one, and `#` starts a comment only at the
start of a line. A mods line with only a vehicle name gives it no part but
hydralics and stereo. A second mods line for a vehicle writes its parts,
hydralics and stereo over the list from the first entry and leaves the
earlier line's entries past them; the converter lists the parts that remain,
and the loader adds hydralics and stereo once, after them, where the game
may hold them twice or mid-list (converter note; vanilla names every vehicle
once). A line with more than 16 parts writes past the game's 18 entries
(converter note); the converter keeps the parts, and the loader leaves out
those past 16 and validate reports them. Wheel positions count over every
line of a set.
Upgrade parts use the vehicle's collision; collision nodes in their glb are
ignored.

- The engine's limits: a vehicle takes 16 entries besides hydraulics and
  stereo, a wheel set holds 15 wheels, 30 linked pairs exist. Entries past
  a limit are left out and validate reports them.
- A new part gets a new ID like any new model; garage cars store the IDs
  of their parts, and `mods/ids.json` keeps them valid. A stored part whose
  mod is gone is left off when the car comes out of the garage.
- The nitro part gives 2 boosts; the vanilla `nto_b_l` and `nto_b_tw` give 5
  and 10, as the game decides by their IDs.
- A part looks its textures up in the shared vehicle textures first, as the
  game does, so its glb names them by `uri` from
  `textures/shared/vehicle/`. A part whose `textureDictionary` names its
  vehicle (`uranus`) shares the vehicle's own dictionary: it holds the
  vehicle's textures first, then the parts' images that neither the vehicle
  nor the shared vehicle textures provide.

### 7.5 Paint, lamps, plates, paintjobs

| Material key | Result in game |
| --- | --- |
| `paint` | The material takes the colour of that slot from the vehicle's current colour combination. |
| `light` | Lamp lens: the shared lamp texture, lit when that lamp is on. The converter also writes the lit lens texture as `emissiveTexture` so editors show it; the game ignores it. |
| `plate` | Number plate: the generated plate text is drawn on this material. |
| `plateBack` | Plate background: the regional plate texture. |
| `remap` | Paintjob placeholder. |
| `dirt` | Dirt texture that fades in with dirt level (needs a dirt fix such as SilentPatch). |
| `envMap.mode` | `wave` or `camera` reflection shine. |

- Paintjobs are `KHR_materials_variants`: every variant of a vehicle glb is a
  paintjob, in variant order, at most 4 (the game holds four). Each variant
  maps the `remap: true` material to a copy whose base colour texture is the
  paintjob texture. The default (no variant) is the unpainted look. In
  Blender, enable the add-on preference "KHR_materials_variants" UI (the
  Resource System add-on does it). A vanilla paintjob TXD gives its variant
  the one texture the game applies, the last of the file; the converter
  drops the others and paintjob TXDs past the fourth (note).
- Colour combinations are the data's `colors`: pairs (a carcols.dat `car`
  line) or quadruples (a `car4` line) of palette indices 0-255 into the
  `col` table of `data/carcols.dat`, all of one length; anything else is an
  error. The game uses the first 8, as it reads 8 from a carcols.dat line
  (validate warns about more). The converter takes the last carcols.dat
  line that names the model, in either section, and writes an index outside
  0-255 as the byte the game stores, its low 8 bits (note).

### 7.6 Vehicle rules the validator checks

- A chassis (every class with component ID 1).
- Automobile, monster truck, quad, trailer: wheels lf, lr, rf, rr, and a mesh
  on the main wheel. Heli and plane: the four wheels (warning).
- Bike and BMX: front and rear wheel.
- Collision.
- At most 6 extras, 4 paintjob variants; `colors` entries of one length.
- Effects other than lights, sun glare and particles (warning, 7.1).
- `gameName`: 1-7 characters, no comma or control character. A space goes
  into the IDE line as `_`, which the game turns back into a space (the IDE
  line splits its columns at spaces).

### 7.7 Handling and new vehicles

Every vehicle has a handling line: a line of `data/handling.cfg`, which the
game still reads. The vehicle's IDE line names it, and the game converts a
vehicle's values to game units as those of its line (the line decides the
RC Bandit's speeds and the reverse speed of two-wheelers).

| Vehicle | Handling line |
| --- | --- |
| Vanilla ID (a mod at a vanilla path) | `handling.legacyName`, required: a line (at most 13 characters) that a vehicle of `content` names, the only lines the plugin knows. |
| New path (new ID) | `handling.legacyName`, which must name such a line; without it, the line of the `basedOn` vehicle, followed through new vehicles. A new vehicle without either, or whose `basedOn` vehicle names no such line, is an error. |

The data's `handling` holds up to four groups:

| Group | Keys |
| --- | --- |
| car | every car key of `handling` (`mass` .. `animGroup`; `modelFlags` and `handlingFlags` optional) |
| bike | `handling.bike` |
| flying | `handling.flying` |
| boat | `handling.boat` |

- A group is complete or left out, as a handling.cfg line has every column:
  a group with a missing or invalid key is an error. A group left out comes
  from the handling line.
- Values are converted to game units exactly as handling.cfg values of the
  handling line are. `transmission.gears` is 1 to 5: the game keeps a
  reverse and five forward gears.
- A vehicle whose groups equal its line's uses the line. A vanilla vehicle
  that changes a line no other vehicle uses, and gives no group the line
  lacks, writes its groups over the line; vehicles that build on that line
  get the changed values. Every other vehicle with changed values gets
  handling of its own (when other vanilla vehicles share the line, for
  example GLENDALE, they keep the line's values).
- 46 vehicles at most get handling of their own (the game reaches 256
  handling IDs and handling.cfg fills 210): vehicles with vanilla IDs first,
  then new vehicles in load order. Any further such vehicle is an error and
  is not loaded.
- A bike, BMX or quad reads a bike record, which only the bike lines of
  handling.cfg have: its line must be one, or the data gives
  `handling.bike`.

`basedOn` on a new vehicle names an existing vehicle asset; the chain is
followed to the first vanilla vehicle. The new vehicle then behaves as that
vehicle in: police and siren behaviour, the siren and roof light, aircraft
guns and missiles, aircraft sounds, boat buoyancy, tow bar and hitch
positions, police occupants, road-block peds, the peds that drive it, and the
rewards for entering it; SilentPatch's special features of the parent (RHINO
wheels, extra ailerons, tow and tractor hooks, Vortex exhaust, FIRELA ladder,
sweeper brushes, newsvan dish, double trailer, Phoenix flutter) apply too.
Its engine sounds come from that vanilla vehicle too (without one it is
silent), and destroying it counts as destroying that vehicle (kill
frenzies, script counters). RC vehicles, trains, Hydra and Vortex
specifics and cheats stay tied to the vanilla model IDs.

Trailer hitch geometry comes from the new trailer's own model, including
when native tow-link scans and attachment pass the trailer itself as the
towing argument. The parent's model does not need to be loaded for this
hitch lookup.

A missing `basedOn` target is ignored with a warning. If a cyclic chain
or a non-vehicle parent prevents reaching a vanilla vehicle, validation
warns that special behaviour and engine sounds are not inherited. A known
`handling.legacyName` can still supply the handling line; without one, an
unresolvable chain rejects the vehicle with a handling diagnostic.

SilentPatch's rotor exceptions are matched by model ID or name and are not
inherited through `basedOn`. Its default Maverick and Skimmer exceptions
disable blurred parts whose original textures are unsuitable. A newly
named copy retains those parts and textures without the original model's
exception. Supply suitable moving parts and textures, or omit the optional
moving parts to keep static rotors or propellers.

## 8. Peds and clothes

### 8.1 Peds

- One or more skinned meshes, bound to exactly the same 32 stock joint
  nodes below, each joint with its `boneId`. Joint names in the glb are
  free; the game gets the engine names.
- Parts are merged into one geometry in node order, with their materials
  and weights preserved. All parts are visible together; this does not
  provide changeable clothing. The combined geometry has at most 65535
  vertices. Each skin may list joints in a different order, but its inverse
  bind matrices must match by joint. All parts must have the same nearest
  joint ancestor (or all hang on the model root), and matching `normals`
  and `lit` mesh settings. Mesh node transforms are ignored, as for a
  single ped mesh; apply transforms and bind parts in the same space.
  Each part's `usedJoints` is checked against its own weights; the merged
  skin uses the union of those lists, or the bones used by weights when
  no list is given.
- The skeleton's shape should match the parent column: bind matrices and
  animations work with any shape, but IK and ragdoll limits assume this one
  (a different parent is a warning).
- Exactly one joint (normally `Root`) may hang directly below the model
  root. The skin may list the joints in any order: the loader builds the
  HAnim order (the table below) from the joint tree. The frames of a joint
  keep the order its node lists its children in (5.3), as the vanilla files
  keep theirs.
- Joints keep their position and rotation; a joint's scale is dropped, as
  the game builds bones from animations (5.2).
- At most 4 bone weights per vertex.
- Ped collision is the game's: collision nodes are ignored.
- Textures: the glb's images, also those no material samples (for example
  the player's `head8bit` and `torso8bit`, with settings from the data's
  `textures`, 13.3). The hand-signal skin texture is found by the ped's
  name, as in vanilla.

CJ uses a shared player texture dictionary. `peds/player.glb` supplies its
initial images; the native clothing builder replaces the dictionary's
textures when it rebuilds CJ from clothing parts and current body stats.
Models sharing that dictionary then see the rebuilt textures, including
`feet`, `head`, `legs` and `torso`, rather than the initial `head8bit` and
`torso8bit` images. Keep the initial images for the model's first load;
edit CJ's visible body through the clothing assets in 8.2.

The stock bones, in the order the game keeps them:

| Order | boneId | Engine name | Parent boneId |
| ---: | ---: | --- | ---: |
| 0 | 0 | `"Root"` | clump root |
| 1 | 1 | `" Pelvis"` | 0 |
| 2 | 2 | `" Spine"` | 1 |
| 3 | 3 | `" Spine1"` | 2 |
| 4 | 4 | `" Neck"` | 3 |
| 5 | 5 | `" Head"` | 4 |
| 6 | 8 | `"Jaw"` | 5 |
| 7 | 6 | `"L Brow"` | 5 |
| 8 | 7 | `"R Brow"` | 5 |
| 9 | 31 | `"Bip01 L Clavicle"` | 4 |
| 10 | 32 | `" L UpperArm"` | 31 |
| 11 | 33 | `" L ForeArm"` | 32 |
| 12 | 34 | `" L Hand"` | 33 |
| 13 | 35 | `" L Finger"` | 34 |
| 14 | 36 | `"L Finger01"` | 35 |
| 15 | 21 | `"Bip01 R Clavicle"` | 4 |
| 16 | 22 | `" R UpperArm"` | 21 |
| 17 | 23 | `" R ForeArm"` | 22 |
| 18 | 24 | `" R Hand"` | 23 |
| 19 | 25 | `" R Finger"` | 24 |
| 20 | 26 | `"R Finger01"` | 25 |
| 21 | 302 | `"L breast"` | 3 |
| 22 | 301 | `"R breast"` | 3 |
| 23 | 201 | `"Belly"` | 2 |
| 24 | 41 | `" L Thigh"` | 1 |
| 25 | 42 | `" L Calf"` | 41 |
| 26 | 43 | `" L Foot"` | 42 |
| 27 | 44 | `" L Toe0"` | 43 |
| 28 | 51 | `" R Thigh"` | 1 |
| 29 | 52 | `" R Calf"` | 51 |
| 30 | 53 | `" R Foot"` | 52 |
| 31 | 54 | `" R Toe0"` | 53 |

### 8.2 Clothes

The game blends each clothing item between a normal, a fat and a muscular
body per vertex, so an item is three meshes with the same vertices.

- `clothes/models/<item>.glb`: a `clothing` asset. The item name is the
  name clothes.dat, shopping.dat, cheats and gang speech use.
- Exactly three skinned meshes with `bodyShape` `normal`, `fat` and `ripped`.
  They must have the same vertex count, the same materials per primitive and
  the same triangles; the game uses the triangles of `normal` only.
- Every primitive needs `NORMAL` and `TEXCOORD_0`, with mesh `normals`
  enabled. The native body blender reads both streams even for untextured
  materials. Missing streams or disabled normals are validation errors.
- `_VERTEX_ID` (float, one value per vertex: the vanilla vertex index) on
  all three meshes lets the loader restore the vertex order Blender changes,
  and join vertices an editor split. Blender exports it when "Export
  Attributes" is on. Every ID from 0 to the largest must be present.
- Skeleton: the item's own joints, 1-64, each with a `boneId` (any bone tag,
  each once), forming one tree. `fat` and `ripped` use joints of `normal`'s
  skin. Joint names are the engine names. Joints keep position and rotation
  only (5.2).
- Joints stand in the bind pose of the skin; meshes bound elsewhere are moved
  into it (warning).
- Materials are untextured: the game composites the item's textures itself.
- Textures: `clothes/textures/<txd>/<texture>.png`, one folder per clothes
  texture dictionary, no `asset.json`. The game uses the first texture of a
  dictionary and looks up body textures by name (`torso`, `torso_fat`,
  `torso_ripped`, `legs...`, `face`); the loader adds the files in descending
  name order, as the vanilla dictionaries are stored, and leaves out names
  over 31 characters (13.1; validate warns). Clothes textures are always
  uncompressed with point filtering. Folders merge file by file across mods.
- The three `torso` variants must have matching image dimensions, as must
  the three `legs` variants. The loader and validate reject mismatches;
  independent families or unused texture names may differ. Match each
  tattoo or clothing overlay to its target body's canvas too: native layer
  composition does not resize images. Validate cannot infer that target
  from arbitrary external clothes.dat or shopping.dat references.
- The optional `clothes` object of the data (`parts`, `textures`,
  `cutsceneModel`) records what clothes.dat and shopping.dat say about the
  item; the game reads those files, not this object.

The Blender add-on's CJ Clothing panel checks the three body shapes,
vertex IDs, topology and shared armature before export. These checks do
not replace `validate` on the GLB: exported vertex and primitive order
must still agree across shapes. See the modding guide's CJ clothing section.

The add-on can prepare a clothing scene from one weighted mesh: a copied
skeleton, three independent meshes with matching IDs and triangles, and
no change to the source geometry. Shape positions initially match; artists
edit them for each body. This does not register new item names in game data.

The add-on's surface transfer can bind an unskinned mesh to an existing
resource skeleton. It interpolates nearest-triangle weights, limits each
vertex to four positive influences and checks user-set distance/discarded
share limits before changing any target. This is an authoring aid; the
exported resource still needs weight/pose inspection and validation.

## 9. Weapons, world objects, named models

### 9.1 Weapons

| Role | Side | Engine frame | Behaviour |
| --- | --- | --- | --- |
| muzzleFlash | | `gunflash` | Hidden, shown with random rotation when firing |
| spinningBarrel | | `minigun2` | Rotated by gun spin speed |
| jetpackNozzle | left, right | `jetball1`, `jetball2` | Nozzle tilt and thrust effects |

- The root may carry the main mesh. Every node is a frame (5.3); each mesh
  stays separate.
- HUD icon and crosshair: images `<model>icon` and `<model>crosshair` of
  the glb that no material samples (13.3).
- Weapon behaviour stays in `data/weapon.dat`, which refers to the model ID.

### 9.2 World objects

- `object` and `timedObject`: every mesh of the model merges into one model
  in root space (5.2), except the damaged meshes, which form the damaged
  model shown after the object breaks. A mesh is damaged when the nearest
  node at or above it that sets `state` says `damaged` (5.3), so `state: ok`
  below a damaged node puts a mesh back into the model. The model needs at
  least one mesh that is not damaged. The damaged model needs the IDE flag
  `damageable` in `flags`; without damaged meshes that flag makes a damage
  model with nothing to draw once damaged, as in the game (warning).
- `role: breakable` meshes are the fragments of breakable objects (glass,
  fences); they are not drawn as part of the model.
- A `tagLayer` material is the spray tag layer of tag objects.
- `animatedObject`: every node is a frame named after its node, because the
  animation targets frames by name; the model plays the clip named like the
  model from its `animationBlock`. Its frames keep position and rotation, and
  their scale goes into their meshes (5.2). `clump` models of IDE `hier` are
  built the same way, frames with their whole transform, and keep the game's
  collision. A skinned one is built like a named clump (9.3).
- These frames carry no HAnim data. 50 vanilla DFFs of such models without
  a skin give their frames bone IDs and a hierarchy, which the converter
  drops (note): the game reads a clump's HAnim data only through a skin.
  `RpAnimBlendClumpInit` gives every frame of a clump without one the bone
  tag -1 (0x4D6640), so its animations bind by frame name; the frame
  plugin's data is read only through `RpHAnimFrameGetHierarchy`, whose
  callers (`GetAnimHierarchyFromFrame`, 0x734AB0, and
  `GetAnimHierarchyFromClump`, 0x734B10) the game reaches only for skinned
  clumps: `CClumpModelInfo::SetClump` (0x4C4F70) and `CreateInstance`
  (0x4C5140) behind the first atomic's skin, the ped model info, skin
  atomics and cutscene objects attached to a skinned one's bone.
- Breakable data (`role: breakable`) works on `object` and `timedObject`
  only: the game breaks a model only when it is a single atomic
  (`BreakObject_c::Init`, 0x59E750), so the converter drops the breakable
  data of clump models with a note, and the loader ignores `role: breakable`
  nodes of every clump, named clumps included (validate warns).
- Texture dictionaries are shared: models whose data name the same
  `textureDictionary` share one dictionary built from all of them, in model
  ID order, each name from the first glb that adds it. When the name is a
  vehicle's or ped's model, the dictionary is that model's own, with the
  objects' textures added after its own (7.4). When no glb of a dictionary
  loads, it is not built and its models are not loaded (2.2).
- The converter writes a texture that two or more models use, or that a
  model finds in a dictionary other than its own (an IDE `txdp` parent,
  `vehicle.txd` for upgrade parts), once as
  `textures/shared/<txd>/<name>.png`, which glbs name by `uri`; the others
  are embedded in the one glb that uses them. A texture whose file path
  would be no content path (2.2) is embedded in each glb that uses it. A glb
  must hold or name every image its materials sample, so a model's
  dictionary holds the `txdp` parent textures it uses itself; the game finds
  them there before the parent's, the same texels. The shared vehicle
  textures stay out of a part's dictionary, since the game looks there first
  (7.4).

### 9.3 Named models and cutscene models

Models without an ID that scripts and cutscenes load by name: special
characters and cutscene props and characters. Their data sets
`loadedByName: true` on a `ped` (a special character with the 32-bone ped
skeleton, `peds/<name>.glb`) or a `clump`: `cutscene/models/<name>.glb` for
the models of cutscene.img, `objects/named/<name>.glb` for the other ones,
skinned special characters without the stock skeleton included.

- The model name is the name the script or the `.cut` file requests.
- `clump`: the root, every node below it and the skin's joints are frames,
  except data nodes (effects, coronas, collision and `role: breakable`
  nodes, none of them drawn), skinned meshes and mesh-only nodes below a
  joint without `extras.gtasa`; the last two are meshes of their nearest
  frame (5.3). Frames, joints included, keep
  their node's whole transform, a mirror as in the left and right cutscene
  hands included (5.2). Joints keep their own `boneId` values (-1 for a
  frame without tag) and their order, which must visit the joint tree depth
  first.
- The Blender add-on retains the complete source for an unchanged imported
  model scene, including other model categories. Guarded position edits on
  one render mesh can also retain source frames and bindings. Rigid meshes
  and skinned meshes may have several material primitives sharing one
  position stream. Separate collision/effect meshes stay unchanged.
  An existing root `drawDistance` can be edited with those positions.
  Compatible custom normal edits can retain the same source data when
  every corner of each original vertex agrees on one direction.
  A single UV layer can also be edited on skinned meshes when all material
  primitives share one float `TEXCOORD_0` stream and every corner/copy of
  each source vertex agrees on its UV. Source frames and other streams
  stay unchanged. Adding UV seams or layers is outside this path.
  Guarded face edits on one skinned triangle primitive can also retain
  source bindings when the original vertex identities and weights stay
  unchanged; positions can move and corner differences may split vertices.
  Internal point identities survive Blender vertex reordering and saving;
  they are not exported. Invalid identities disable this retention.
  Deleting imported vertices can retain bindings too: rebuilt streams
  remove source points with no surviving imported copy and remap indices.
  Added vertices or changed weights can use captured per-joint affine
  corrections to reconstruct source-space points and normals under the
  unchanged skeleton. Positive weights keep their values. This requires
  float position/normal/weight streams, 8- or 16-bit joints, no tangents
  and compatible other attribute layouts. Singular weighted corrections
  stop export. Newly retained skinned models with explicit inverse binds
  can move or rotate existing rest bones with the same names and hierarchy.
  The add-on preserves local affine stretch, shear and reflection while
  updating source frames, inverse binds and corrected geometry together.
  Original joint/weight rows survive when retained point identities and
  their imported group values remain unchanged, including weights clipped
  by Blender's group representation. Changed weights use authored values.
  A temporary original-rest export checks other structure, allowing only
  `0.000003` absolute rounding in node transforms and inverse binds.
  Unsupported rest changes stop export and keep the previous destination.
  Older scene records need reimport for this path; earlier affine guard
  records still reject unsafe rest edits.
  For unchanged mesh geometry, normal data and vertex weights, source
  normals stay byte-exact when old and new skin corrections give normalized
  directions within `0.00001` per component. This avoids decoding drift
  across repeated rest edits; changed geometry disables this reuse.
  Supported model imports repair Blender's nonunit custom-normal fans by
  separating their incident sharp edges and restoring imported directions
  within `0.0007` per component, without changing positions or faces.
  Zero-area faces have no geometric normal space in Blender and are
  excluded from this repair; their original source data remains retained.
  Rebuilt geometry can reuse private accessor slots and repack unreferenced
  buffer views without renumbering skin accessors. Unknown extensions or
  opaque extras disable this compaction; referenced images and binds stay.
  These face edits can be combined with an existing root `drawDistance`.
  The modding guide lists the required unchanged data. Other edits use
  Blender's exported transforms.
- The converter drops the lights a DFF clump carries, with a note: a light
  acts only in a world, and the game never adds a model clump to one
  (`RpWorldAddClump`, 0x751300, and `RpClumpForAllLights`, 0x749C00, have no
  caller in the game's code).
- Vehicle material keys (`paint`, `light`, `plate`, `remap`) work on cutscene
  cars.
- Textures referenced by `uri` from `textures/shared/vehicle/` are the shared
  vehicle textures the game already has.
- A cutscene model whose dictionary has a parent in `data/txdcut.ide` (a
  vehicle's dictionary) gets the parent's textures its materials use copied
  into its glb (note), as 9.2 says for parent textures: the game finds them
  in the model's own dictionary before the parent's, the same texels.

Cutscene files are `cutscene/<name>/<name>.cut` and `<name>.dat` in the
game's text format, and the animation library `anims/<name>.glb` with
`cutscene: true`.

## 10. Effects (2dfx)

Effects are nodes: the position is the node's origin, placed by every
transform above it. The fields are the engine's values: every vector is in
GTA axes and every size in metres, offsets are relative to the effect
position, and the node's own rotation and scale do not turn or scale them
(warning when set).

| Type | Node | Fields |
| --- | --- | --- |
| light | a node with a `KHR_lights_punctual` point or spot light and `corona` | colour = the light colour (linear); `coronaTexture`, `shadowTexture`, `coronaFarClip`, `pointLightRange`, `coronaSize`, `shadowSize`, `shadowIntensity`, `shadowZDistance`, `flash`, `reflection`, `flare`, `fogType`, `flags`, `legacyFlags`, `direction`, `alpha` |
| particle | `effect.type: particle` | `fx`: effect system name from effects.fxp |
| attractor | `effect.type: attractor` | ped attractor: `attractor`, `queueDir`, `useDir`, `forwardDir`, `script`, `probability`, `flags` |
| sunGlare | `effect.type: sunGlare` | sun glint point |
| interior | `effect.type: interior` | procedural interior: `interior`, sizes, doors, windows, no-go areas, `seed`, `status`, `rotation` |
| enex | `effect.type: enex` | entrance or exit: `name`, `interior`, `enterAngle`, `radius`, `exitPosition`, `exitAngle`, `skyColor`, `timeOn`, `timeOff`, `flags` |
| roadsign | `effect.type: roadsign` | `size`, `rotation`, `lines` (up to 4), `hiddenLines`, `charsPerLine`, `palette`, `legacyFlags` |
| triggerPoint | `effect.type: triggerPoint` | `id` (slot machines) |
| cover | `effect.type: cover` | AI cover point: `direction`, `usage` |
| escalator | `effect.type: escalator` | `bottom`, `top`, `end`, `direction` |

- The light's intensity, range and spot angles are not used
  (`pointLightRange` is the light radius; Blender drops glTF light range).
  The colour's alpha is `corona.alpha`. Traffic light phases still come from
  the light colour.
- Corona and shadow textures are names from the particle textures; `fx`
  names come from effects.fxp.
- A light without `corona` is ignored; a `corona` without a light is an
  error.
- A value the game stores without a name in the schema (a flash or flare
  pattern, cover usage, escalator direction, attractor or interior type) is
  written as its integer; flag bits without a name are `legacyFlags`. Both
  reach the game unchanged.
- Optional parts of the game's own entries stay optional: a light without
  `direction` and an `enex` without `timeOn` and `timeOff` are written in
  the shorter forms vanilla files use, which the game reads as direction
  [0, 0, 1] and hours 0-24.
- `lines` are the lines a road sign shows. Its four line slots store text
  past them too, which the game never draws: `hiddenLines` keeps it, and
  without it those slots hold underscores, as in the vanilla files.
- The effects of a model belong to the model, not to one of its meshes. A
  DFF stores 2dfx per geometry, but the game reads only those of the model's
  atomic, or of one atomic of a clump (`CBaseModelInfo::Get2dEffect`,
  0x4C4C70; `CClumpModelInfo::SetClump`, 0x4C4F70), and never those of a
  damaged atomic (`CDamageAtomicModelInfo::SetDamagedAtomic`, 0x4C48D0). The
  converter keeps the ones the game reads and notes the others as dropped.
- Where each type acts. Every frame the game shows lights and sun glare
  (`CEntity::ProcessLightsForEntity`, 0x6FC7A0, which vehicles run from
  `CVehicle::PreRender`, 0x6D6480). When it creates a model's instance
  (`CEntity::CreateEffects`, 0x533790) it starts particles on the instance,
  adds entrances and escalators where the instance is at that moment, and
  places a road sign at its effect position alone, so a road sign's position
  is a world position (the vanilla road signs store world coordinates). Peds
  take attractors from buildings and objects, the game takes interiors and
  cover points from buildings and trigger points from objects. Section 7.1
  says what this means on a vehicle.

## 11. Collision

| Shape | Node | Data |
| --- | --- | --- |
| sphere | empty node, `collision.shape: sphere` | centre = node origin; `radius` times the node's scale; `surface`, `piece`, `lighting`, `light` |
| box | empty node, `collision.shape: box` | centre = node origin; `size` (full extents along the node's axes, times its scale); `surface`, `piece`, `lighting`, `light` |
| mesh | mesh node, `collision.shape: mesh` | triangles, placed by every transform above them; surface and lighting from each primitive's collision material (`surface`, `lighting`); `faceOrder` |
| shadow mesh | mesh node, `collision.shape: mesh`, `role: shadow` | the shadow mesh, as a mesh |

The loader compiles the collision of a glb the same way for every model:
spheres, boxes and meshes in node order (depth first below the root), and the
model is what the game keeps of a COL3 entry. Shapes and faces keep their
order, which the game uses: it decides which contacts fill the game's
contact limits and which faces its plants grow on first.

- The game's spheres have one radius and its boxes follow the model axes. A
  sphere's node must scale it the same along every axis, and a box's node may
  scale, mirror or turn it by right angles only; anything else is an error
  (the loader then takes the sphere or the axis-aligned box around the
  shape). Use a collision mesh for other shapes.
- Collision nodes are never drawn; the base colour of a collision material is
  a preview. Every primitive of a collision mesh needs a collision material.
- The faces of a mesh come primitive by primitive, each primitive's triangles
  in order. `faceOrder`, a list of `[primitive, count]` runs that each take
  the next triangles of that primitive, gives another order; it must take
  every triangle once. The converter writes it where vanilla faces of
  different surfaces alternate. Blender keeps it while the mesh is unchanged;
  after editing the mesh, delete it (`validate` reports one that no longer
  fits).
- The game stores mesh vertices in steps of 1/128 m; each corner takes the
  nearest step, which must lie within 255.99 m of the model origin. Corners
  on the same step share one stored vertex.
- A model with more than 80 faces gets face groups, boxes the game tests
  before the faces in them. The face list is cut, without reordering it,
  where the face count times the horizontal area of the box around the face
  centres, summed over both sides, is least, until no group holds more than
  50 faces; each group's box holds its faces' corners. Faces that lie
  together in the list make tight groups. Vanilla models have groups exactly
  above 80 faces, but the game's tool cut them by a rule the files do not
  show and boxed its vertices before rounding them: converted models get
  29 363 of the 36 435 vanilla groups, whose boxes lie within 1/256 m of the
  vanilla ones on all but 134 of 176 178 sides (12 mm at most).
- Bounds: the root's `collisionBounds` with all four values, else the box
  around every sphere, box and vertex, the shadow mesh's included, and the
  sphere around that box.
- A model holds at most 65535 spheres, boxes, faces and shadow faces and
  65536 distinct vertices per mesh; a vehicle's compiled collision fits in
  16384 bytes.
- `surface`: a surfinfo.dat name (for example `TARMAC`, `CAR_PANEL`),
  default `DEFAULT`. Glass, plants and moving vehicle parts
  (`CAR_MOVINGCOMPONENT`) work through their surfaces.
- `lighting`: face brightness 0-15, day and night. Defaults, the values the
  vanilla files hold most: vehicles 15/15 (all 2682 faces of their
  collision), everything else day 15, night 0 (406 899 and 264 298 of the
  1 191 528 faces of the COL files).
- `piece`: the vehicle part a sphere or box belongs to (damage), else stored
  as is. `light`: the fourth surface byte, kept from vanilla files; no game
  code reads it, and the game leaves it unwritten for COL1 data.
- Every entry is compiled as COL3. The game keeps the same data from COL2,
  COL3 and COL4 entries; the version, the triangle plane offset and the COL4
  field are not kept. It keeps COL1 vertices in 1/128 m steps cut toward
  zero, and the converter writes them so.
- Vehicles need collision. World objects get their collision compiled into
  the collision file that names them; peds, clothes, weapons and upgrade
  parts use the game's or the vehicle's collision. A collision chunk inside
  a non-vehicle DFF is never used by the game (`LoadClumpFile`, 0x5372D0,
  attaches it to vehicles only; `LoadAtomicFile`, 0x5371F0, never). The
  converter writes the collision the collision files give the model and
  notes such a chunk as dropped; a model no collision file names gets the
  chunk's shapes as its own.
- The entries of a collision file (`collision/*.col`) that name a world
  object with a glb are compiled from that glb; their bytes in the file are
  not used. Entries that name no such object stay as they are. When a world
  object's collision cannot be compiled, it takes the collision of the next
  lower layer's copy of the asset (2.2), and has none when no copy compiles;
  `validate` reports the error.
- New world objects, which no collision file names, get theirs in extra
  collision slots, one per folder of their glbs (`objects/my-map/`) while
  the game's 255 slots last, the rest sharing the last one. Each slot
  streams by the area its objects' IPL placements cover, like the game's own
  files, so keep one map area per folder. A new object without collision
  nodes gets an empty collision model.

## 12. Animation libraries

### 12.1 Library

- `anims/<name>.glb`: an `animationLibrary` asset. The name is the
  animation block name (at most 15 characters) that peds.ide,
  vehicles.ide, animgrp.dat and scripts use. A new name adds a new block.
- `preload: true`: the library replaces `anim/ped.ifp` (loaded at start).
  `cutscene: true`: a cutscene's animation, loaded by the cutscene by name.
- The glb holds a root, the skeleton the clips animate, and one glTF
  animation per clip. Clip names: 1-23 characters, unique ignoring case.
  Meshes and skins are ignored; converted libraries carry a skin without mesh
  so Blender imports one armature.

### 12.2 Binding

- A channel's target node with a `boneId` animates that bone; a node without
  `boneId` animates the frame of the same name (Blender's `.001` removed).
- Node names hold at most 23 characters (27 in cutscene libraries).
- `rotation` and `translation` channels are used. The game has no scale
  keys (ANP3 keys hold none and it skips the scale of ANPK `KRTS` keys), so
  a `scale` channel must hold exactly 1 and is then ignored; any other scale
  rejects the library. Morph weights are ignored.
- `LINEAR` and `STEP` interpolation are used as stored; `CUBICSPLINE` is
  resampled at 60 keys per second and may not list stored keys (12.3).
- Key times must increase. At most 65535 keys per bone.
- q and -q are the same rotation, but a cutscene plays its clips compressed
  with the angle between keys as stored. The loader puts each key in the
  hemisphere of the one before, except a key `storedValues` lists, so a
  Blender export with flipped keys plays the same.

### 12.3 Clip timing and stored keys

The game plays every bone's keys from that bone's first key, and a clip lasts
until its latest key. Converted clips count each bone's times from its first
key and store the original time of that first key in the sampler's
`extras.gtasa.start`, so the clip length survives.

A key the glTF data cannot hold is listed in the sampler's extras with what
the game gets, and the loader uses the listed value:

- `storedTimes`: `[index, seconds]` of keys whose time is not `start` plus
  the input time. IFP keys may repeat a time or step back (cutscenes, by up
  to 0.021 s), and inputs must increase, so such a key's input is 1 ms after
  the previous one.
- `storedValues`: `[index, x, y, z(, w)]` in glTF axes: rotations whose
  length is off 1 by more than 0.00769 (the limit glTF-Validator accepts),
  zero or not finite, rotations in the other hemisphere of the key before,
  and translations that are not finite. The output holds the rotation at
  unit length, or the previous key's when it has no direction, and the
  previous key's translation.
- `index` is the key's index in the sampler; indices increase. A float a
  JSON number cannot carry exactly (not finite or subnormal) is `"0x"` and
  the eight hexadecimal digits of its bits.

All three keys are optional. Blender drops sampler extras: the clip then
starts at 0, repeated times stay 1 ms apart and listed values become the
outputs.

### 12.4 Compression

- The loader hands the game an ANP3 package. Its clips are compressed to
  1/4096 rotation, 1/1024 m translation and 1/60 s time steps, each value
  rounded to the nearest step, so converted keys come back exactly.
- `compressed: false` on an animation keeps the clip in floats. A clip with
  a time over 546 s, a translation over 32 m, a rotation component over 8
  or a value that is not finite does not fit the steps and is kept in
  floats as well (validate warns).
- `floatKeys: true` on the root, written for libraries converted from an
  ANPK file (`las` and the cutscenes): the loader hands the game the floats
  as an ANPK package, and the game cuts them to 16 bits on load as it does
  the vanilla file, truncating rotations and translations and rounding
  times. Cutscene libraries always reach the game this way; the cutscene
  decides which clips stay in floats.
- `compressed: false` has no effect with `floatKeys` or in a cutscene
  library (validate warns): the game's ANPK loader compresses every clip
  its caller does not list (`CAnimManager::LoadAnimFile`, 0x4D47F0), and
  only the cutscene manager passes a list, the `uncompress` section of the
  `.cut` file; streamed blocks and `anim/ped.ifp` pass none. Remove
  `floatKeys` to keep a clip in floats.

### 12.5 Converted libraries

- Every key of the IFP becomes a glTF key, with 12.3 for the times and
  values glTF cannot hold.
- A sequence of a clip that a later one replaces (the same bone ID, or
  without IDs the same name ignoring case) never plays and is left out; the
  clip keeps its length.
- The scale of ANPK `KRTS` keys is left out; the game skips it.
- `ResourceConverter verify` rebuilds the package of each library and
  compares every key with the IFP bit for bit.

## 13. Textures

### 13.1 Images

- PNG (8-bit gray, RGB, RGBA, palette; of a 16-bit sample the loader keeps
  the high byte, which validate notes) or baseline JPEG, embedded or
  referenced by `uri`.
- Texture alpha comes from the image: a PNG with an alpha channel or a `tRNS`
  chunk has alpha; other PNGs and JPEGs have none.
- The converter embeds every image of an asset in its glb, except the
  textures several assets share (9.2), which stay PNG files under
  `textures/` that the glbs name by `uri`.
- A `uri` is relative to the glb's folder, with URI escapes such as `%20`
  for a space in a path. A file the mod lacks is looked up in lower layers
  by the same path, so a mod can use base textures, for example
  `../textures/shared/vehicle/vehiclegeneric256.png` from a vehicle glb. A
  uri may not leave the content folder.
- A uri names a file under `textures/`. A built texture dictionary is kept
  until its glb or a file under `textures/` changes (13.2), so an edit of an
  image file elsewhere shows only after that; validate warns.
- The texture name is the image name (embedded) or the file name without
  extension (uri). Some names matter to the game: weapon icons, the ped
  hand-signal skin, clothes textures, the shared vehicle textures.
- A texture name holds at most 31 characters: a TXD stores it in a 32-byte
  field, which the game's reader (0x4CD820) hands to `RwTextureSetName`
  (0x7F38A0), and that keeps 31 characters of a longer name, which
  materials, looking textures up by their whole name, would never find. The
  loader leaves a texture with a longer name out of every dictionary (model
  textures, texture folders, clothes); validate warns.
- Names compare without regard to case. Of two textures of one name in a
  dictionary the game finds the one read last: `RwTexDictionaryGtaStreamRead`
  (0x730FC0) adds each texture with `RwTexDictionaryAddTexture` (0x7F3980),
  which links it at the head of the dictionary's list, and
  `RwTexDictionaryFindNamedTexture` (0x7F39F0) walks the list from the head.
  So in a model's dictionary a later image of the glb replaces an earlier
  one of the same name; validate warns. The converter takes the texture the
  game finds and notes the hidden ones.

An image URI that resolves to no file produces a validate warning. A usable
DDS alternative may still supply the texture. With neither available, the
material loads without that texture; this alone does not reject the model
or make the loader use a lower layer's model.

A PNG may carry a DDS: the block-compressed texture made from it. Converted
content carries one for every vanilla DXT texture, holding the vanilla
blocks and mip levels, so the content loads exactly as the vanilla game with
or without `cache/`. One exception: vanilla TXDs store the smallest mip
levels of some textures with no data, and the game leaves those levels as
the driver allocated them, so their content differs between loads. The DDS
keeps the vanilla level count and fills each such level with the first
block of the last level that has data.

- The DDS of an image of the glb is the image that `MSFT_texture_dds` names
  on a texture whose `source` is the PNG: embedded (`image/vnd-ms.dds`) or
  by `uri`. A DDS image is no texture of its own.
- The DDS of a PNG file (a `uri` image without `MSFT_texture_dds`, a PNG in
  a texture folder, a file an `envMap` or `specular` reference names) is the
  file of the same name ending in `.dds` next to it;
  one named by a `uri` is looked up through the layers like the PNG.
- The DDS records the PNG it was made from: its header's first reserved
  words (`dwReserved1`) hold the characters `PNGH` and the SHA-256 of the
  PNG file (32 bytes).
- The loader takes the DDS when it is a 2D DXT1, DXT3 or DXT5 DDS that
  records the SHA-256 of the PNG as it is now, has the PNG's size, the format
  the texture hints resolve to (13.2) and mip levels exactly when `mipmaps`
  is true, and the texture is no normal map. The blocks and levels are used
  unchanged.
- Otherwise the PNG is compressed as 13.2 says: an edited PNG wins over its
  DDS. `validate` reports a DDS the loader does not take.

### 13.2 Texture hints

`material.extras.gtasa.textureHints.<slot>` sets how the game stores the
texture:

| Key | Values | Default | Meaning |
| --- | --- | --- | --- |
| `compression` | `auto`, `none`, `bc1`, `bc2`, `bc3` | `auto` | `auto`: DXT1 without alpha, DXT5 with alpha. `none`: uncompressed 32-bit. `bc1`, `bc2`, `bc3`: DXT1, DXT3, DXT5. A compressed texture whose size is not a multiple of 4 stays uncompressed, unless the loader takes its DDS (13.1). |
| `mipmaps` | bool | true | Generate mipmaps: every level down to 1x1, each texel the mean of the 2x2 texels above it. Colour is averaged in linear light (5.7), `metallicRoughness` and `occlusion` textures as stored, normal maps as vectors made unit length again; alpha as stored. |
| `rasterFormat` | string | | The vanilla format, for information. |
| `filterMode`, `addressU`, `addressV` | RW numbers | from the sampler | The raster's RW filter mode (0-6) and addressing (0 none, 1 wrap, 2 mirror, 3 clamp, 4 border) as stored, in place of the sampler's (5.8). |

- Normal maps are stored as DXT5 with X in alpha and Y in green unless
  `compression` is `none`; author them as ordinary RGB normal maps.
- An image used by several materials: an explicit `compression` beats
  `auto`; between two explicit values the first material wins (warning).
  Its first use (5.8) decides whether it is colour, data or a normal map.
- The loader takes the DDS that stands for the PNG (13.1) first; else a
  compressed texture whose size is not a multiple of 4 stays uncompressed;
  else it is compressed when first loaded and kept in `cache/textures/`,
  keyed by the PNG's SHA-256 and the hints. An entry is used only with the
  format, size and levels it should have. Deleting the folder only costs the
  time to compress again.
- Built models (vehicles, peds, world objects, weapons and models loaded by
  name), texture dictionaries, animation packages and collision archives are
  kept in `cache/native/`, one file each, and built again when an asset's
  glb changes, a texture dictionary also when a file under `textures/` does;
  the new file replaces the old one. A copy of an asset that fails to build is
  remembered and skipped, in favour of the next lower copy, until its files
  change.
- `cache/` belongs to one build of the plugin, which `cache/build.txt`
  names. Another build (a new version, or a Debug build of the same one)
  moves everything in `cache/` into a `cache/stale-*` folder at its start,
  deletes that folder in the background and fills `cache/` anew; so does a
  cache without `build.txt`. So nothing in `cache/` carries a version of its
  own: every file in it is one this build wrote.

### 13.3 Images no material samples

An image of the glb that no material samples (neither a texture slot nor a
texture its extras name, 6.4) still joins the model's texture dictionary
under its name, with its DDS (13.1): weapon HUD icons, a ped's `head8bit`
and `torso8bit`, textures of a vanilla dictionary no material uses. The
dictionary holds the glb's images in image order, so the converter writes
these images after the sampled ones in the vanilla dictionary order. The
order matters where the game takes a dictionary's first texture, as the
hand objects of gang signs do with a ped dictionary that holds no texture
named after the ped (the `CHandObject` constructor's `GetFirstTexture` call,
0x59EF7A). Their settings are the data's `textures.<name>` (names compare
without regard to case):

| Key | Values | Default |
| --- | --- | --- |
| `filter` | `nearest`, `linear` (with the mip mode the texture allows), `none`, `mipNearest`, `mipLinear`, `linearMipNearest`, `linearMipLinear`, or the RW filter mode as a number | `linear` |
| `wrapU`, `wrapV` | `repeat`, `mirror`, `clamp`, `none`, `border`, or the RW addressing as a number | `repeat` |
| `mipmaps` | bool | true |
| `compression` | as 13.2 | `auto` |
| `rasterFormat` | as 13.2 | |

An entry for an image a material samples is ignored, since the material's
sampler and texture hints decide, and an entry that names no image of the
glb is ignored; validate warns about both.

### 13.4 Texture folders

HUD, fonts, menus, radar tiles, particles and other textures without a model
are folders of PNG files (file name = texture name), each with its DDS when
a `<name>.dds` is next to it (13.1). Having no glb to carry data, a folder
holds it in `asset.json`, a `textureSet` manifest (`#/$defs/textureSet` of
the schema): the vanilla dictionary it stands for and the raster and
sampling settings of its textures, which no PNG holds.

```json
{
  "type": "textureSet",
  "legacyTxd": "models/hud.txd",
  "defaults": { "compression": "none", "mipmaps": false },
  "textures": { "radardisc": { "filter": "nearest" } }
}
```

- `legacyTxd` names the vanilla dictionary the folder replaces: a path
  relative to the game folder, or `<archive>/<entry>` for one inside an IMG
  archive (`models/gta3.img/radar00.txd`).
- Folders are found only at `ui/<name>`, `ui/<group>/<name>` and
  `textures/<name>`. A mod replaces a folder whole, so copy every PNG you
  keep, with its DDS.
- `defaults` applies to every texture (as 13.3, with `mipmaps` default
  false); `textures.<name>` overrides one.

## 14. Maps and streamed data

- `maps/default.dat` and `maps/gta.dat` replace the game's level files. A
  line whose path contains `/` names a path in the content (for example
  `IPL maps/la/lae.ipl`, `IDE maps/la/LAe.IDE`,
  `COLFILE 0 maps/coll/WEAPONS.COL`); a line with a vanilla path reads that
  file of the game as before.
- Resolved `IPL` and `TEXDICTION` paths exceeding the filename buffer use a
  byte-exact copy under `cache/l/`, retaining the original basename for
  related IPL lookup. Source files and registration names do not change.
  The compact path must fit 61 bytes, leaving room for sanitized line
  endings and a terminator. If the basename itself prevents this, or the
  copy cannot be written, the level file cannot be prepared; the Debug log
  reports the failure. Vanilla physical paths also must fit 61 bytes; use
  logical paths for mod files. Validate cannot predict runtime cache write
  access.
- The IDE files under `maps/` keep the game's text format. The data of a
  model's glb replaces its line; the `txdp` (texture parents) and `2dfx`
  sections and the lines of models without a file (special character and
  cutscene slots) are read from the IDE file.
- Other path keywords pass their physical path directly, without staging.
- Validate checks level-file references and the 61-byte `IPL`/`TEXDICTION`
  filename limit.
  A basename that fits by itself but cannot fit a compact cache alias gets
  a warning: its physical installation path may still fit. Validate cannot
  predict the player's installation path or cache write permissions.
- `maps/streaming.json` holds `resources`, the streamed files in the vanilla
  order, and `textureDictionaries` and `animationBlocks`, the texture
  dictionary and animation block names in the order the game's IMG
  directories registered them. Saves store resource flags and IPL slots by
  position and scripts refer to streamed scripts by index, so keep the order
  and add new names at the end.
- IPL, COL, path node (`nodes<N>.dat`), recording (`.rrr`) and script
  (`.scm`) files keep the game's formats; replace a file by providing the same
  path in a mod.
- Recording frames and streamed script bytecode are read by the game's own
  consumers. `ResourceConverter validate` does not inspect these binary
  payloads; they must follow the native formats. The glTF and texture-set
  layer fallback does not validate their contents.
- A mod places objects with an IPL file of its own, for example
  `maps/my-map/my-map.ipl`, named by an `IPL` line in its copy of
  `maps/gta.dat`. IPL lines give model IDs, so a new object placed there
  requests its ID with `legacyId` (2.3). Two mods that change
  `maps/gta.dat` replace each other's copy (2.2).

The Blender add-on can create separate arrow-marker placement scenes from
exported world-object GLBs with explicit `legacyId`, and write text IPL
`inst` records. Markers store positions in GTA coordinates; IPL rotation
uses the conjugate of the marker quaternion because the game conjugates
it on loading. Name order determines instance indices; LOD object links
are rewritten to those indices. Instance scale/shear, constraints,
animation, invalid LOD links and small tilts discarded by the game's
heading shortcut are rejected. Resource GLBs and level files stay separate;
the user registers the new IPL path in the mod's `maps/gta.dat`.
This helper does not extend the native map format or the converter's IPL
validation coverage. Gameplay still checks placement and streaming.

## 15. Blender workflow

Ped accessory binding and clothing preparation bake geometry transforms
using the inverse transpose for corner normals. Mirrored transforms reverse
winding while retaining normal and UV corner association. Blender packs
custom normals, so the baked values need not equal ideal float vectors bit
for bit; this does not change the native file format.

For imported clothing, unchanged positions and normals are restored at
their source precision, avoiding Blender's bind-pose round-off and normal
rounding. Per-field snapshots include vertex IDs and bind transforms;
edited fields are exported from Blender. Geometry modifiers, shape keys
and object constraints disable restoration. Private source records are
not included in exported GLBs.

Ped and clothing exports retain every positive bone influence, including
weights below Blender's glTF exporter threshold. A vertex needs one to
four positive bone influences. Temporary export attributes are removed
from the GLB; original mesh and weight data in Blender stay unchanged.

**Reuse Reference Textures** packs matching unchanged source PNGs and
retains their verified DDS and sampler data. Matching includes alpha and
color space. It copies reference raster settings to connected Principled
slots; unsupported or channel-combining shader graphs still require export
validation. This does not change the loader's texture rules.

Model exports include images used by their material graphs or
glTF material texture slots, MatFX references and names in the root's
`textures` settings. Their DDS alternatives are retained. Unrelated images
in the Blender file are excluded from exports. Declare an intentional
unused dictionary texture in the root's `textures` settings to retain it.

**Prepare Weapon Model** packs an optional HUD icon PNG and records its
dictionary name independently of the Blender image name. The record
survives saving the blend; exports retain that image and remove private
ownership records. Renaming the Blender image does not rename its game
texture. **Prepare Tuning Part** sets the existing upgrade fields for slot,
vehicle fitment or wheel sets and optional shop data. Both tools copy
selected unskinned geometry into a separate scene with the cursor at zero;
they do not register weapon types or create vehicle tuning mounts.

Blender 5.2 or later with the Resource System add-on
([`extras/blender/resource_system/`](../extras/blender/resource_system),
installed as described in the [modding guide](modding.md#install-the-blender-add-on)).

### 15.1 Import and export

- The Asset panel can create a new box object with box collision in its own
  scene, or import a user-converted reference into a separate scene. A new
  model drops `legacyId`; a new vehicle sets `basedOn` to the reference
  path. Replacement mode keeps the original identity. These tools use the
  existing format and do not register new clothing or animation names.
- File > Import > GTA SA Resource System (.glb) and File > Export > GTA SA
  Resource System (.glb) use the right glTF options. Always use them instead of
  the plain glTF importer and exporter: the add-on always writes the custom
  properties, which hold the asset data (section 4), keeps shared textures
  referenced by `uri`, keeps the images no material samples (13.3),
  restores the filter Blender changes on the texture of each image's first
  use, the one the loader samples it with (5.8), gives every texture whose
  PNG is unchanged its DDS back (13.1), and turns off the importer option
  that crashes on files without materials (animation libraries). With the
  plain exporter, turn on Include > Custom Properties, or the glb carries no
  asset data.
- Import and export take the category folder (section 3) from the file's
  path; export the glb into the category folder of its type.
- Export runs Check Scene first and, when the path to `ResourceConverter.exe`
  is set in the add-on preferences, validates the file.
- Every model export includes only the active scene. Other scenes in the
  blend are kept for editing and are not additional exported resources.
- The game-view preview's wheel copies, paint and visibility changes are
  excluded from saved `.blend` files and Resource System GLB exports.
  Saving restores the preview afterward; loading or disabling clears it.
- Vehicle preview paint uses `content/data/carcols.dat` in the selected
  game directory. A missing converted palette leaves paint untinted;
  the preview does not read the original `data/carcols.dat`.

Options the add-on sets, for reference: export GLB with custom properties,
attributes (for `_NIGHT_COLOR` and `_VERTEX_ID`), the active colour attribute
as `COLOR_0`, not all colour attributes, normals, UVs, tangents, lights,
materials, images unchanged and unused images kept, skins with 4 influences,
rest-position armature, animations as one glTF animation per action without
forced sampling, Y up, no Draco or meshopt compression; import without
merging vertices, Blender bone heuristic, custom properties imported.

### 15.2 Editing GTA data

The sidebar tab "GTA SA" edits the asset data on the root object (Asset)
and `extras.gtasa` of the active object (Node), its mesh (Mesh) and its
material (Material) from the schema: drop-downs for enums, flag lists,
vectors and nested groups; keys a role does not allow are hidden. The Asset
panel shows the category folder, the type it gives and the keys of that
type (handling, colours, flags, draw distance, `preload`, ...); in
`objects` it changes the type of a world object by adding the keys the type
needs and removing the others. "Add GTA SA data" gives an object an empty
`gtasa` to fill in. Wheel upgrades have a typed `wheelSets` list with add,
edit, remove and reorder controls. Entries choose set 0-3 and an optional
position 0-14; an unset position follows explicitly positioned wheels.
The editor preserves other root fields and rejects duplicate memberships,
invalid entries and removal of the last set. Reordering this list does not
change the explicit wheel position within a set. Dictionary texture settings
have typed add/edit/remove controls for root `textures`. Each hint can remain
unset; filters and addressing accept named or stored numeric modes. An
optional packed Blender image binds the exact image to its game name,
retaining verified DDS/URI metadata through export. Bindings survive blend
saves and are not exported. Removing the declaration clears its binding but
does not delete image data. Copied images with ambiguous ownership cancel
export; assign a separately loaded packed image to resolve the binding.
Vehicle extra rules have typed add/edit/remove
and reorder controls, with at most two rules, A then B. Optional lists retain
up to three distinct ordered indices 1-6, including explicit empty lists.
`fullRandom` keeps but ignores its list; removing all rules restores the
stock random-selection fallback. This edits selection metadata and does not
create extra components. Material UV animations have typed metadata and key
editors. They retain name-only placeholders, optional slot/duration fields,
equal-time key order and untouched key values; edited keys must remain in
time order with finite values representable as 32-bit floats. Names must fit
31 UTF-8 bytes. Reordering/removing animations preserves effective slots by
making old implicit assignments explicit where needed. The key list is
paged in groups of 32; its page setting is not exported. Opening zero-time
keys determine the native channel grouping (6.4), which imported edits
must preserve. Viewport playback and Blender Action conversion are not
provided by this editor.

The add-on preserves JSON's signed zero in stored UV values, including the
integer spelling `-0`. Import stages it as `-0.0` for Blender's decoder;
the source GLB and relative image locations stay unchanged. This does not
promise bit parity for unrelated geometry or colour transformations.

UV animation `interpolation` is `parameter` (default, preserving earlier
Resource System files) or `linear`. The converter writes `linear` for the
original RenderWare linear interpolator; other converted parameter keys
keep the default. Parameter `uv` values are rotation in radians, U/V scale,
skew and U/V offsets, with identity `[0,1,1,0,0,0]`. Linear values are
`[a,b,c,d,tx,ty]`, with identity `[1,0,0,1,0,0]`. Changing this field changes
how the stored six values are interpreted; it does not convert them. The
loader writes the corresponding RenderWare interpolator type. Name-only
entries use the engine's placeholder regardless of this field.

### 15.3 Things Blender changes

| Blender behaviour | What to do |
| --- | --- |
| Adds an armature node above the scene | Nothing; the root is found by its role. |
| Splits a mesh on a bone into a bone and a mesh object below it | Nothing; the mesh-only node below a joint is a mesh of the joint's frame (5.3). |
| Drops a face that uses the same vertices as another face | Nothing; the add-on's import gives such a face copies of the vertices, which the exported file keeps as vertices of their own. |
| Writes strips and fans as triangle lists | Nothing; the engine draws the same triangles as lists (5.5). |
| Writes the primitives of a mesh in material slot order | Keep `materialSlots` (6.2) in step when material slots change, or remove it. |
| Swaps the corner UVs of faces lying on the same positions | Check such faces after a round trip. |
| Can change imported custom normals slightly | Check the exported model's shading; a round trip need not preserve normal values exactly. |
| Stores 8-bit ("Byte Color") vertex colours | Use float "Color" attributes (5.7). |
| Exports the active colour attribute as day colours | Keep the day colours active, not `_NIGHT_COLOR`. |
| Writes Closest as a mip filter | Harmless; the add-on restores the original filter. |
| Drops `MSFT_texture_dds` and loads each DDS as an image of its own | Nothing; the add-on removes those images and gives the DDS back to each PNG that is unchanged. An edited PNG is compressed by the game. |
| Rebinds skinned meshes to the rest pose | Expected; clothes handle it. |
| Has no shear or mirroring in a bone's rest pose | Use the guarded source-retention paths above for existing-bone motion and rotation. Changes to the joint hierarchy remain unsupported by these paths. |
| Flips some quaternion keys | Nothing; the loader aligns them (12.2). |
| Merges keys closer than 0.01 frame | Keep keys apart; converted repeated times are 1 ms apart, which it keeps. |
| Drops texture-level extras, glTF light range, texture and animation sampler extras | Keep GTA data on nodes, meshes and materials. The add-on retains unchanged imported clips and transform channels inside the blend file; edited channels use Blender's keys and may lose stored keys (12.3). |
| Adds `.001` to duplicate names | Stripped by the loader. |
| Applies no modifiers on export | Apply them yourself (except armatures). |
| Holds signed 32-bit integers only; its importer keeps a `gtasa` object with an unsigned value from 2^31 up (`inverseBindWords` pad words, `hierarchyFlags`, `positionRule`) as text | Nothing; the add-on's import and export turn such text back into data, keep the value as the negative number with the same 32 bits (the sidebar shows it so), and write it back unsigned. |

## 16. Validation

Vehicle conversion resolves a non-default wheel model ID through the final
loaded IDE catalog. It writes the logical `vehicles/upgrades/<name>` path
in `wheels.model`. The supported target is an atomic `wheel_` part in
`veh_mods.ide` registered by `carmods.dat`; missing IDs and other targets
produce a conversion error. The default `-1` stays `null`. Bike and BMX
column 12 is a steer angle and is never looked up as a model ID. This does
not change the loader's existing logical wheel-reference format.

The Blender wheel-model editor exposes the optional `wheels.model` path or
`null` value. Selecting a GLB checks its upgrade category and wheel slot,
then stores its logical path without a file extension. Removing the field
preserves sibling wheel settings; absent and explicit null remain distinct
stored values. The exported resource still needs dependency validation.
For a freshly imported vehicle with a `wheels` object, changing only its
model field retains the source frames and geometry. Other wheel settings
must remain unchanged; old saved scenes need a fresh import for this guard.

Vehicle verification also compares root data with the converter's
representation of the original IDE, carcols.dat, carmods.dat and
handling.cfg. This includes identity, class, flags, extra rules, wheels,
colours, upgrades and handling blocks. The original IDE chooses the
reference vehicle class; a changed `vehicleType` is a difference. Root
texture settings are excluded from this data comparison because scene
embedding determines them; texture states are compared separately.

`ResourceConverter verify <originalGameDir> <convertedGameDir> --asset plants`
compares the grass DFFs with `content/plants/` and their shared grass
textures, including native atomic layout, geometry, materials and effect
data. `--asset plants/<name> --glb <file>` checks one edited grass GLB.
An empty selection, missing grass folder or unknown explicit name is an
error. Plant conversion also runs this comparison with `--verify`;
the output needs its converted `textures/grass` dictionary. These checks
compare assets; they do not test in-game scattering or streaming.

```powershell
ResourceConverter validate <path> [--game <gameDir>] [--verbose]
```

`<path>` is a mod folder, a mod zip, a glb, a texture folder or its
`asset.json`, or the game folder (every mod in load order). A glb in a
category folder is checked as its asset (section 3); one outside them is
checked without its type's rules (warning). Without `--game`, the game
folder is the nearest folder above the path that contains `content`.

The report lists per asset:

- error: the game rejects the asset or misbehaves (the vanilla asset is used
  instead);
- warning: it loads, but something is ignored or lost;
- info (with `--verbose`): notes.

The exit code is 0 without errors. The validator runs the code the game uses
to build models, so its errors are the ones the game would reject.

## Appendix A. handling.cfg columns

Where each handling.cfg column goes in the vehicle data's `handling`. The schema
gives each key's range and the vanilla values.

| Line | Columns | Manifest key |
| --- | --- | --- |
| car | A | `handling.legacyName` (at most 13 characters) |
| car | B, C, D | `mass`, `turnMass`, `dragMultiplier` |
| car | E (not used, absent in data) | removed |
| car | F, G, H | `centreOfMass` |
| car | I | `percentSubmerged` |
| car | J, K, L | `tractionMultiplier`, `tractionLoss`, `tractionBias` |
| car | M, N, O, P, Q, R | `transmission.gears`, `maxVelocity`, `engineAcceleration`, `engineInertia`, `driveType`, `engineType` |
| car | S, T, U, V | `brakeDeceleration`, `brakeBias`, `abs`, `steeringLock` |
| car | a-g | `suspension.forceLevel`, `dampingLevel`, `highSpeedComDamp`, `upperLimit`, `lowerLimit`, `frontRearBias`, `antiDiveMultiplier` |
| car | aa, ab, ac | `seatOffsetDistance`, `collisionDamageMultiplier`, `monetaryValue` |
| car | af, ag | `modelFlags[]`, `handlingFlags[]` as flag names |
| car | ah, ai, aj | `frontLights`, `rearLights`, `animGroup` |
| `%` boat | B-D | `handling.boat.thrustY`, `thrustZ`, `thrustAppZ` |
| `%` boat | E-G | `aqPlaneForce`, `aqPlaneLimit`, `aqPlaneOffset` |
| `%` boat | H | `waveAudioMult` |
| `%` boat | I-K, L-N | `moveResistance[3]`, `turnResistance[3]` |
| `%` boat | O | `lookLRBehindCamHeight` |
| `!` bike | B-E | `handling.bike.leanFwdCOM`, `leanFwdForce`, `leanBakCOM`, `leanBackForce` |
| `!` bike | F-H | `maxLean`, `fullAnimLean`, `desLean` |
| `!` bike | I-K | `speedSteer`, `slipSteer`, `noPlayerCOMz` |
| `!` bike | L-P | `wheelieAng`, `stoppieAng`, `wheelieSteer`, `wheelieStabMult`, `stoppieStabMult` |
| `$` flying | B-O | `handling.flying.thrust`, `thrustFallOff`, `yaw`, `yawStab`, `sideSlip`, `roll`, `rollStab`, `pitch`, `pitchStab`, `formLift`, `attackLift`, `gearUpR`, `gearDownL`, `windMult` |
| `$` flying | P, Q-S, T-V | `moveResistance`, `turnResistance[3]`, `speedResistance[3]` |
| `^` anim group | all | stays in `data/handling.cfg` (global table; `animGroup` refers to it) |

Boats reinterpret some car columns (J bank force, K rudder turn force, L speed
steer falloff, ...); the data keeps car names so values are unchanged.
Schema ranges include every vanilla value; each description gives the vanilla
range (210 car, 12 boat, 13 bike, 24 flying lines).
