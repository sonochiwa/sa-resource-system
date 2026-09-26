#pragma once

#include <string>
#include <vector>

// ResourceConverter convert <gameDir> <outDir>
//     [--asset vehicles/<name> | anims | anims/<name>]... [--verify]
// Without --asset every vehicle and every animation library is converted.
// args excludes the program name and the command word.
int RunConvert(const std::vector<std::wstring>& args);
