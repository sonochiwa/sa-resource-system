# Resource System

`ResourceSystem.asi` is a GTA San Andreas plugin that loads the game's
models, textures and animations from glTF files and plain folders instead of
IMG archives.

The stock game keeps every model, texture, animation and collision file in
RenderWare binaries packed into IMG archives, so a mod has to overwrite files
inside those archives, and two mods that touch the same file collide. The
plugin reads the same content from glTF 2.0 models, one file per model with
its game data inside, and PNG images that `ResourceConverter.exe` converts
once from your own copy of the game, and from mod folders and zips dropped
into `mods`. After the conversion the game opens none of its IMG archives
or loose model, texture, animation, collision and map files. Other game files,
such as handling tables, the main script and the FX project, keep their
native formats under `content/data` and can be replaced through mod layers.
Native GXT localizations likewise load from `content/text`, with complete
language-file overrides from mod folders and ZIPs.
Transferred native files and level descriptors have no original-path
fallback. Startup and whole-game validation reject missing required content;
use the upgrade steps below for an older converted installation.

## Features

- Loads vehicles and their upgrade parts, peds, clothes, weapons, world
  objects, grass, animations, cutscene models and the HUD, font, menu and
  radar textures from the converted content.
- Loads the object type, map, collision, path, car recording and script
  files from folders; the game opens none of its IMG archives.
- A mod is a folder or a zip in `mods`: it replaces an asset by using the
  same path, or adds a new one under a new path. An optional load order
  decides which mod wins.
- New models get a free model ID automatically, kept in `mods\ids.json`.
- Ped models can combine separate body, clothing and accessory meshes in one
  GLB on a shared skeleton.
- New tuning parts fit the vehicles or wheel sets they name and are sold in
  the mod garages; new map objects collide like the game's own.
- New vehicles take their handling from their model file and can behave as a
  stock vehicle for sounds, sirens, weapons and other special features.
- Invalid glTF assets and texture sets fall back to the next lower mod,
  then to the converted original; one that no layer can build is left out
  instead of crashing the game.
- Draws materials with metallic, roughness, normal, occlusion or emission
  data with physically based shading; every other material keeps the stock
  look.
- Compresses new textures and builds models, texture dictionaries and
  animations once, and keeps the results in `cache` for later starts; a new
  version of the plugin replaces the whole cache at its first start.
- Verifies the bytes it replaces before writing and refuses to patch any
  other executable.

## Requirements

- GTA San Andreas 1.0 US (Hoodlum executable).
- An ASI loader, such as Silent's ASI Loader or Ultimate ASI Loader.
- About 4.5 GB of free disk space for the converted content and the cache.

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
   .\ResourceConverter.exe convert-data . content
   ```

3. Start the game.

The conversion writes `content` into the game directory from the game's own
files, so no Rockstar file is ever distributed. The game then no longer
reads the original IMG archives, `anim\ped.ifp`, the TXD and DFF files under
`models`, the COL files of `models\coll`, the IDE and IPL files of `data` and
`data\carmods.dat`; keep them, in place or in a folder of their own, to
convert again with a newer version. The converter takes such a folder as its
game directory when it also holds `data\gta.dat`, `data\default.dat` and the
other data files it reads:

```powershell
$source = 'D:\GTA SA original files'
.\ResourceConverter.exe convert $source .
.\ResourceConverter.exe convert-data $source content
```

Move only files whose replacements have been converted and checked in-game.
Native `data` files, available `text\*.gxt` and `models\effects.fxp` are
included by `convert-data`; keep the original directories if another
installed mod needs their physical files. Keep all five standard language
files: American, French, German, Italian and Spanish.
Audio and movies remain in place. The converter's source folder alone is not
a complete game installation.

For an update, close the game and back up the working plugin, converter,
`content`, `mods` (including `mods\ids.json`), settings and saves. Replace
the plugin and converter together. Keep existing `content`; a routine
update needs no conversion unless its release notes say otherwise.

When upgrading from a version before 0.10.0, run the following command
against your preserved original files, which must include `data`, `text`
and `models\effects.fxp`. The source is not the stripped game directory:

```powershell
$source = 'D:\GTA SA original files'
.\ResourceConverter.exe convert-data $source content
```

This updates converted data and copies native data, FX and languages into
existing `content`, preserving its models and textures. It overwrites matching
converted files; keep your own edits in `mods`. Do not delete `content` or
use it as the original source. If a future release requires a full rebuild,
convert preserved originals into a separate output directory, validate it
and keep the working content until its replacement has passed in-game checks.

Before starting either a new or updated installation, check its base content:

```powershell
.\ResourceConverter.exe validate content
```

Resolve errors before playing. Validation cannot prove native file syntax or
in-game behaviour; see the [user testing checklist](docs/testing.md).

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
with the right options and edits their game data. It checks ped parts and CJ
clothing before export and previews clothing body shapes and textures;
installation and use are described in the modding guide.

An original world-object example is in
[extras/examples](extras/examples/README.md).

## Release Integrity

Releases are built by GitHub Actions from the tagged commit and carry a
SHA-256 file. Releases of the public repository also carry a
build-provenance attestation:

```text
gh attestation verify ResourceSystem-v0.10.1.zip -R sonochiwa/sa-resource-system
```

## License

MIT. See [LICENSE](LICENSE).
