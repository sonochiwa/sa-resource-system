#pragma once

#include <string>
#include <vector>

// ResourceConverter verify <gameDir> <outDir>
//     [--asset vehicles | vehicles/<name> | anims | anims/<name> | peds | peds/<name>]...
//     [--glb <file>]
// Verifies every category the options name in one run.
// args excludes the program name and the command word.
int RunVerify(const std::vector<std::wstring>& args);
