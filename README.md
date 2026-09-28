# Resource System

`ResourceSystem.asi` is a GTA San Andreas plugin that loads the game's
models, textures and animations from glTF files and plain folders instead of
IMG archives.

The stock game keeps every model, texture, animation and collision file in
RenderWare binaries packed into IMG archives, so a mod has to overwrite files
inside those archives, and two mods that touch the same file collide. The
plugin reads the same content from glTF 2.0 models, JSON manifests and PNG
images that `ResourceConverter.exe` converts once from your own copy of the
game, and from mod folders and zips dropped into `mods`. The game's data
files, such as `handling.cfg`, `carcols.dat` and `main.scm`, and the vehicle
upgrade parts are still read from the game's own files.

## Features

- Loads vehicles, peds, clothes, weapons, world objects, animations,
  cutscene models and the HUD, font, menu and radar textures from the
  converted content.
- Loads map, collision, path, car recording and script files from folders
  instead of IMG archives.
- A mod is a folder or a zip in `mods`: it replaces an asset by using the
  same path, or adds a new one under a new path. An optional load order
  decides which mod wins.
- New models get a free model ID automatically, kept in `mods\ids.json`.
- New vehicles take their handling from their manifest and can behave as a
  stock vehicle for sounds, sirens, weapons and other special features.
- An asset a mod breaks falls back to the next lower mod, then to the
  converted original.
- Draws materials with metallic, roughness, normal, occlusion or emission
  data with physically based shading; every other material keeps the stock
  look.
- Compresses new textures and builds models, texture dictionaries and
  animations once, and keeps the results in `cache` for later starts.
- Verifies the bytes it replaces before writing and refuses to patch any
  other executable.

## Requirements

- GTA San Andreas 1.0 US (Hoodlum executable).
- An ASI loader, such as Silent's ASI Loader or Ultimate ASI Loader.
- About 3 GB of free disk space for the converted content and the cache.

Other executables are not supported; on them the plugin stays inactive and
the game loads its own files.

## Installation

1. Extract `ResourceSystem.asi` into the GTA San Andreas directory or its
   `scripts` directory, and `ResourceConverter.exe` into the GTA San Andreas
   directory.
2. With the game closed, open PowerShell in the game directory and convert
   the game's files once:

   ```powershell
   .\ResourceConverter.exe convert . .
   .\ResourceConverter.exe convert-data . content\base
   ```

3. Start the game.

The conversion writes `content\base` and `cache` into the game directory
from the game's own files, so no Rockstar file is ever distributed. Leave
the original files in place; the game still reads them.

Mods go into `mods` in the game directory, one folder or zip each. Check a
mod before starting the game; the plugin itself writes no log, and this
command reports the problems that make the game skip an asset:

```powershell
.\ResourceConverter.exe validate mods\my-mod
```

Delete `cache` only with the game closed; it is rebuilt at the next start.
Keep `mods\ids.json`: it keeps the model IDs of new models stable, and saves
rely on them.

To make mods, see the [format specification](docs/format.md) and the
[modding guide](docs/modding.md). The Blender add-on in
[extras/blender](extras/blender/resource_system) imports and exports models
with the right options and edits their game data.

## Release Integrity

Releases are built by GitHub Actions from the tagged commit and carry a
SHA-256 file and a build-provenance attestation:

```text
gh attestation verify ResourceSystem-vX.Y.Z.zip -R sonochiwa/sa-resource-system
```

## License

MIT. See [LICENSE](LICENSE).
