#pragma once

#include <string>
#include <vector>

// ResourceConverter convert-objects <gameDir> <outDir> [--shard <i>/<n>]
//     [--model <name>]... [--verify]
// ResourceConverter verify-objects <gameDir> <outDir> [--shard <i>/<n>]
//     [--model <name>]... [--glb <file>]
// args excludes the program name and the command word.
int RunConvertObjects(const std::vector<std::wstring>& args);
int RunVerifyObjects(const std::vector<std::wstring>& args);
