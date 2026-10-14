#pragma once

#include <string>
#include <vector>

// ResourceConverter verify <gameDir> <outDir>
//     [--asset <category> | <category>/<name>]... [--shard <i>/<n>] [--glb <file>]
// Supports vehicles, anims, peds, texturesets, clothes, objects, weapons,
// upgrades, plants and cutscenes.
// Verifies every category the options name in one run.
// args excludes the program name and the command word.
int RunVerify(const std::vector<std::wstring>& args);
