#pragma once

#include <string>
#include <vector>

// ResourceConverter verify <gameDir> <outDir>
//     [--asset vehicles/<name> | anims | anims/<name>]... [--glb <file>]
// args excludes the program name and the command word.
int RunVerify(const std::vector<std::wstring>& args);
