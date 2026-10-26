Resource System v{version}
https://github.com/sonochiwa/sa-resource-system

GTA San Andreas 1.0 US plugin. Requires an ASI loader.

Installation
  Extract ResourceSystem.asi into the game directory or its scripts
  directory, and ResourceConverter.exe into the game directory. With the
  game closed, open PowerShell in the game directory and convert the
  game's files once:

    .\ResourceConverter.exe convert . .
    .\ResourceConverter.exe convert-data . content

  Check the converted base before starting the game:

    .\ResourceConverter.exe validate content

  Resolve errors before playing. Keep the original game files outside the
  working content folder for future conversions, including data, text and
  models/effects.fxp. Keep all five standard GXT language files. Leave audio
  and movies in place; other mods may also need original physical files.

Updating
  Close the game. Back up the working plugin, converter, content, mods
  (including mods/ids.json), settings and saves. Replace the plugin and
  converter together. Keep existing content. Routine updates need no
  conversion unless the release notes say otherwise.

  From a version before 0.10.0, update the existing content from preserved
  original game files, not from a stripped installation:

    $source = 'D:\GTA SA original files'
    .\ResourceConverter.exe convert-data $source content
    .\ResourceConverter.exe validate content

  This preserves converted models and textures but overwrites matching
  converted data. Keep your own edits in mods. Do not delete content or
  use it as the original source. For a required full rebuild, convert into
  a separate output directory and check it before replacing working content.

Mods
  Mods go into the mods folder of the game directory; each model is one
  .glb file that carries its game data. Check a mod with:

    .\ResourceConverter.exe validate mods\my-mod

  Blender add-on installation and modding guide:
  https://github.com/sonochiwa/sa-resource-system/blob/main/docs/modding.md

  User testing and bug reports:
  https://github.com/sonochiwa/sa-resource-system/blob/main/docs/testing.md

Created by sonochiwa. MIT license.
