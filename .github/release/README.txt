Resource System v{version}
https://github.com/sonochiwa/sa-resource-system

GTA San Andreas 1.0 US plugin. Requires an ASI loader.

Installation
  Extract ResourceSystem.asi into the game directory or its scripts
  directory, and ResourceConverter.exe into the game directory. With the
  game closed, open PowerShell in the game directory and convert the
  game's files once:

    .\ResourceConverter.exe convert . .
    .\ResourceConverter.exe convert-data . content\base

  Then start the game. Mods go into the mods folder of the game directory;
  check one with:

    .\ResourceConverter.exe validate mods\<mod>

Created by sonochiwa. MIT license.
