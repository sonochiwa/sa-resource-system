#pragma once

#include <string>
#include <vector>

// ResourceConverter convert <gameDir> <outDir>
//     [--asset vehicles | vehicles/<name> | anims | anims/<name> | peds | peds/<name>]...
//     [--verify]
// Converts every category the options name in one run; without --asset
// every vehicle, animation library and ped is converted.
// args excludes the program name and the command word.
int RunConvert(const std::vector<std::wstring>& args);
