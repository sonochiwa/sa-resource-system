#pragma once

#include <string>
#include <vector>

// ResourceConverter convert <gameDir> <outDir>
//     [--asset <category> | <category>/<name>]... [--shard <i>/<n>] [--verify]
// with the categories vehicles, anims, objects and weapons. Converts every
// category the options name in one run; without --asset every asset is
// converted.
// args excludes the program name and the command word.
int RunConvert(const std::vector<std::wstring>& args);
