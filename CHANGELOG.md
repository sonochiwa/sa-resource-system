# Changelog

## 0.1.0

- Added loading of vehicles, peds, clothes, weapons, world objects,
  animations and cutscene models from glTF files.
- Added loading of the HUD, font, menu, radar and effect textures from PNG
  folders, and of map, collision, path, recording and script files from
  folders instead of IMG archives.
- Added mods as folders or zips in `mods`, with an optional load order.
- Added new vehicles with automatic model IDs, their own handling and the
  behaviour of a stock vehicle.
- Added physically based shading for materials with PBR data.
- Added `ResourceConverter.exe`, which converts the game's files once and
  validates mods.
- Added a Blender add-on for editing and exporting models, in
  `extras/blender` of the repository.
