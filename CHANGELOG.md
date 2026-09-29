# Changelog

## 0.2.0

- Fixed `state: ok` below a damaged node, which now keeps a mesh on the
  intact object.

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
