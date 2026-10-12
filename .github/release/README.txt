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

  Then start the game. When the release notes of an update ask to convert
  again, delete the content folder first and run both commands. Mods go
  into the mods folder of the game directory; each model is one .glb file
  that carries its game data. Check a mod with:

    .\ResourceConverter.exe validate mods\my-mod

  Blender add-on installation and modding guide:
  https://github.com/sonochiwa/sa-resource-system/blob/main/docs/modding.md

Created by sonochiwa. MIT license.
