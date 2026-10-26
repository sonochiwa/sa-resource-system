# Changelog

## 0.10.2

- Fixed the Blender vehicle paint preview to read `content/data/carcols.dat`
  after native data migration, without using the original physical path.

## 0.10.1

- Fixed installation and upgrade instructions to preserve converted content
  and use retained original files for required data migrations.
- Added a user testing checklist and reproducible bug report guidance.

## 0.10.0

- Added native GXT localizations under `content/text`, including folder and
  ZIP overrides and GXT reopens for mission text. User mission-pack files
  and writes are not redirected.
- Changed `convert-data` to copy available `text/*.gxt` files unchanged.
  Native GXT payloads are not validated; keep complete valid language files
  and test translations in-game. Keep the original folder if another
  installed mod still needs its physical files.
- Removed original-path fallback for transferred native data, GXT, FX and
  level descriptors. Startup and whole-game/base-content validation check
  required converted entry files before native loading.

## 0.9.0

- Added layered loading of native `data/` files through the game's CFileMgr,
  including relative paths. Folder and ZIP mods replace complete files;
  missing content retains the original path and writes are never redirected.
- Changed `convert-data` to copy remaining native data unchanged alongside
  the FX project, excluding converted legacy formats and level descriptors.
  Keep the original `data` folder until game checks pass and other installed
  plugins no longer need its physical files. Native syntax and bytecode
  require in-game testing.

## 0.8.0

- Added `content/data/effects.fxp` loading, including folder and ZIP mod
  overrides. `convert-data` copies the original project unchanged; older
  content still uses `models/effects.fxp` when no layer provides it.
- Changed conversion to include the FX project. Run `convert-data` from your
  original game files before removing the old `models` folder; keep files
  there if another mod requires them.

## 0.7.0

- Fixed unsafe UV animations passing validation and reaching native playback;
  Blender reports unfinished key sets before export and keeps them editable.
- Fixed unsupported original UV key links changing during conversion;
  conversion now rejects links that cannot be preserved.
- Fixed initialization continuing after queued hooks fail to apply.
- Fixed missing level-file references and overlong IPL/TEXDICTION filenames
  escaping validation, and avoided unnecessary copies for other path types.

## 0.6.0

- Added Blender creation tools for objects, clothing, vehicle components,
  weapons and tuning parts, with checked skin-weight transfer.
- Added Blender editors for wheel sets, extra rules, dictionary textures,
  UV animation keys, material order and skin joints.
- Added world-object placement scenes and IPL export in Blender, plus an
  original object example and its source script.
- Added original grass and vehicle-data verification, and conversion of
  custom vehicle wheel references with checks for unsupported targets.
- Fixed unsafe startup patching when another plugin blocks initialization.
- Fixed long mod paths overflowing the game's map filename buffer.
- Fixed cyclic vehicle parents overflowing the stack, invalid inherited
  behaviour chains passing checks, and unloaded trailer hitch geometry.
- Fixed freezes when animated materials, such as waterfalls, come into view
  and preserved their original interpolation during conversion.
- Fixed aircraft weapon checks corrupting the game's state.
- Fixed fake helicopter models being rejected after object-type parsing.
- Fixed missing clothing UVs, disabled normals and mismatched body texture
  sizes passing checks before crashing the game's body blender.
- Fixed Blender round trips losing model and animation data, part order or
  untouched buffers, including vehicle identity, wheel and position edits.
- Fixed Blender exports including unrelated scenes or ambiguous texture
  pixels, and accessory normals under mirrored or uneven scaling.
- Fixed stale Blender lists, forgotten asset folders, incorrect collision
  fields and joint reordering after adding an unused joint.
- Fixed Blender preview wheels and paint leaking into saved scenes or
  remaining after disabling the add-on.
- Fixed converter output replacement losing complete files on write failure
  or interruption; documented saved-vehicle dependencies when removing mods.
- Improved Blender import speed for models with retained source data and
  checks for edits that cannot preserve imported skeleton transforms.

## 0.5.0

- Added Blender reference texture reuse with RGBA checks, original PNG/DDS
  preservation and reference raster settings for connected texture slots.
- Added a Blender tool that binds new rigid ped accessories to a chosen bone,
  preserves their placement and existing parts, and prepares their skin
  weights and bind space for export.
- Added a Blender scene-check list with full messages, related-object
  selection and a text report, refreshed by checking or exporting.
- Fixed Blender scene-check selection confusing objects with equally named
  meshes, materials or scenes; texture warnings now find related parts and
  exclude unrelated ped and clothing textures.
- Fixed ped and clothing exports including unrelated images from other
  scenes or unused Blender data; referenced textures and DDS are retained.
- Fixed Blender exports dropping small positive ped and clothing bone
  weights; all four influences retain their stored Blender values.
- Fixed unchanged imported clothing losing position and normal precision
  on export; edited fields keep the current Blender data.
- Fixed Blender validation leaving stale results or showing a traceback when
  the converter path is missing or cannot be started; the report now shows
  the current error or that validation was not run.

## 0.4.1

- Added a modding workflow for body, clothing and accessories in one ped GLB.
- Fixed skinned models accepting zero, negative or non-finite bone weights,
  or truncating oversized 16-bit joint indices; validate reports the affected
  vertex and original joint index.
- Fixed render meshes accepting non-finite positions or coordinate overflow
  after applying node transforms; validate reports the affected vertex.
- Fixed Blender ped and CJ clothing checks accepting invalid bone weights,
  and clothing checks accepting a skeleton outside the exported scene.
- Fixed ped and clothing exports being blocked by invalid materials used
  only in another Blender scene.
- Fixed failed Blender exports overwriting an existing GLB; the file is
  replaced only after export and texture restoration succeed.
- Fixed Blender exports losing shared texture paths, DDS alternatives or
  texture filters, mixing image metadata for `.001` names, and duplicating
  identical images after imports into several scenes.
- Fixed missing-image warnings claiming the texture is absent when a DDS
  alternative may still supply it.
- Fixed object reload tests retaining marker templates, and unreadable or
  empty model-list tests reporting a successful finish.

## 0.4.0

- Added clothing texture dictionary previews and body-stat blending of RGB
  and UV coordinates in Blender.
- Added a CJ Clothing panel and checks of body shapes, vertex IDs,
  topology, skeletons and weights before Blender export.
- Added CJ clothing shape previews and Fat/Muscle sliders in Blender;
  previews do not change the exported body shapes or saved scenes.
- Added ped models with separate body, clothing and accessory meshes in
  one GLB on a shared skeleton.
- Added a Ped Parts panel and checks before ped export in the Blender
  add-on; ped export includes only the active scene.
- Fixed loading screen texture paths when original model folders are absent.
- Fixed ZIP mods with one content folder being mistaken for a wrapper folder.
- Fixed clothing preview visibility restoration after renaming meshes.
- Fixed ped export accepting disconnected skeletons in the Blender add-on.
- Fixed Blender import of untextured models with materials but no images.

## 0.3.0

- Added an Asset panel to the Blender add-on that edits a model's data on
  its root node.
- Added Show as in game to the Blender add-on: hides damaged, low-detail and
  helper nodes, puts the wheel on every wheel and tints the paint.
- Changed every asset but texture folders into one glb, `<folder>\<name>.glb`,
  whose root node holds the data `asset.json` held and which embeds its
  textures; delete `content` and run `convert` and `convert-data` again.
- Changed validate to report a glb without data on its root node, or with
  an unknown key in that data, as an error.
- Changed the `lod` key of objects to `lodModel`, and named models that are
  no peds from `peds` to `objects\named`.
- Changed the converted content from `content\base` to `content`; delete
  `content` and convert again.
- Changed the folder of built models, dictionaries and animations from
  `cache\cooked` to `cache\native`.
- Changed the cache to hold one plugin build: another build, this version's
  first start included, moves the old `cache` aside and deletes it in the
  background, and a rebuilt file replaces the one it updates.
- Removed `formatVersion` from the content and from `mods\ids.json`; run
  `convert` and `convert-data` again.
- Removed PNG files beside a model, the `model` and `type` keys and the
  `slot` key of peds: images no material uses are part of the glb, and the
  folder gives the type.

## 0.2.0

- Added new tuning parts in mods: a part names the vehicles or wheel set
  that take it, and the mod garages sell it at its own price and name.
- Added collision for world objects that mods add, streamed by the area of
  their map placements.
- Added validation warnings for scale that a vehicle part, upgrade mount,
  joint or animated object frame cannot keep, saying where it goes.
- Added `usedJoints` to skinned meshes: the skin's used-bone list as the
  game's files store it; run `convert` again to update `content\base`.
- Added validation notes for 16-bit PNG files and for specular data the
  game drops.
- Changed vehicle upgrade parts into `upgrade` assets that replace
  `carmods.dat`; run `convert` again to update `content\base`.
- Changed animation libraries with scale keys other than 1 to be rejected;
  the game plays no scale.
- Changed frames of clumps, weapons, cutscene models and vehicle frames
  other than parts to keep the node's scale, shear and mirroring.
- Changed collision spheres and boxes to take their node's scale; an uneven
  sphere or a box turned off the model axes is a validation error.
- Changed the converter to keep data it dropped or rewrote: draw distances,
  unnamed flags and 2dfx values, UV sets, MatFX effects, texture sampling,
  clump atomics and skin data; run `convert` again.
- Changed the frames of a model to follow the glb's node graph: empty `gtasa`
  objects are no longer needed, and vehicle names the engine would misread
  get a `~` prefix instead of `node<N>`.
- Changed asset paths to allow spaces, `+`, parentheses and the other
  characters Windows file names hold except commas; `modelName` is removed,
  as every model is named by its folder. Run `convert` again.
- Changed frame names over 23 characters from a silent rename into an error.
- Changed vehicle node names to keep `_ok`, `_dam` or `_vlo` when `state`
  and `lod` match them, so converted vehicles keep their vanilla frame
  names; run `convert` again.
- Changed vehicle handling: a partial handling group, a new vehicle without
  `basedOn` or `legacyName` and a vehicle past the 46 with handling of
  their own are errors validate reports, instead of taking another line.
- Changed vehicle `colors` to pairs or quadruples of indices 0-255 and
  `gameName` to refuse commas; other values are errors instead of rewrites.
- Changed world object collision to always come from the glb, with the
  game's face order and face groups; run `convert` again to update
  `content\base`.
- Changed world object names to at most 21 characters, the most a collision
  entry stores.
- Changed a world object whose collision cannot be built to take the next
  lower layer's collision instead of the game's.
- Changed skins with a key frame size other than 36, hierarchy flags 0x1 or
  0x2 or matrix flags RW does not define into errors; the engine cannot run
  them.
- Changed meshes to load as stored: equal vertices stay apart and each
  primitive is drawn in order, strips as strips; the Blender add-on's import
  keeps faces that share another face's vertices. Run `convert` again.
- Changed two UV animations in one material slot into a validation error.
- Changed ped joints to keep the glb's child order, as the game's files do.
- Changed loose PNG files to join the dictionary in the order `asset.json`
  `textures` lists them, the order of the game's files.
- Changed two textures of one name in a dictionary to keep the later one,
  the one the game finds, instead of the first; validate also warns about
  clothes texture names over 31 characters.
- Changed generated mipmaps to average colour in linear light and to keep
  normal map vectors at unit length.
- Changed object textures from a parent dictionary and textures whose names
  hold spaces or brackets into shared files; run `convert` again.
- Removed the `collision` selection of `convert`; `cache` holds no vanilla
  collision any more.
- Fixed vanilla textures being compressed again after `cache` was deleted:
  the converted content keeps them as DDS beside each PNG, and an edited PNG
  still wins. Run `convert` again to update `content\base`.
- Fixed `state: ok` below a damaged node, which now keeps a mesh on the
  intact object.
- Fixed converted models drawing their surfaces, see-through ones included,
  in another order than the game's files, and their frames and vertices
  moving by rounding; run `convert` again.
- Fixed objects losing a UV animation their game file names but does not
  hold.
- Fixed garage cars whose stored part came from a removed mod; they come
  out without it.
- Fixed converted animations, most of them cutscenes, whose key times and
  rotations differed from the game's files; run `convert` again.
- Fixed the mirrored right hand of the cutscenes (`cspl1_r`); run `convert`
  again to update `content\base`.
- Fixed the Blender add-on failing to register in Blender 5.2.
- Fixed the Blender add-on showing unset numbers such as `keyFrameSize` as 0
  instead of their default.
- Fixed the Blender add-on losing the GTA data of joints whose skin matrix
  words reach 2^31, which Blender stored as text; they now round-trip.
- Fixed tuning parts differing from `carmods.dat`: a part a car lists twice
  stays listed twice, and the two Slamvan bonnets it never names are plain
  objects. Run `convert` again to update `content\base`.
- Fixed a busy machine starting the game with the vanilla fonts, HUD or
  models: the game now waits for the plugin before it starts RenderWare.
- Fixed new bikes, BMX and quads without a bike handling record reading
  past the game's records; they now need one.
- Fixed converted collision differing from the game's: boxes off by a float
  step and faces in another order; run `convert` again.
- Fixed glTF samplers swapping RW filter modes 4 and 5, which point- and
  linear-sample the other way round; run `convert` again.
- Fixed named clumps drawing their breakable and collision meshes; clumps
  ignore breakable nodes, as the game does, and validate warns.
- Fixed a converted clump frame below a bone that holds one mesh turning
  into the bone's mesh; `validate --verbose` notes nodes read that way.
- Fixed validate saying nothing about `compressed: false` in a library with
  `floatKeys` or a cutscene library, where the game compresses the clip.
- Fixed the converter reading a modified `carmods.dat` differently from the
  game: section words, vehicles without parts and repeated mods lines.
- Fixed `cache\textures` entries of an older encoder being used; entries
  carry the encoder version and are checked before use.
- Fixed PBR materials converting colours with a 2.2 power instead of the
  sRGB curve the rest of the format uses.
- Fixed an object dictionary none of whose glbs loads being installed empty
  instead of failing like any other dictionary.
- Fixed the Blender add-on giving the base colour sampler to normal and
  emissive uses of an image; it restores the sampler of the first use.
- Fixed vehicles dropping every effect but lights; validate warns about the
  effect types that a vehicle leaves in place or never uses.

## 0.1.0

- Added loading of vehicles, peds, clothes, weapons, world objects,
  animations and cutscene models from glTF files.
- Added loading of the HUD, font, menu, radar, effect and grass textures
  from PNG folders, and of object type, map, collision, path, recording and
  script files from folders; the game no longer opens its IMG archives.
- Added vehicle upgrade parts and grass models to the converted content.
- Added mods as folders or zips in `mods`, with an optional load order.
- Added new vehicles with automatic model IDs, their own handling and the
  behaviour of a stock vehicle.
- Added physically based shading for materials with PBR data.
- Added `ResourceConverter.exe`, which converts the game's files once and
  validates mods.
- Added a Blender add-on for editing and exporting models, in
  `extras/blender` of the repository.
