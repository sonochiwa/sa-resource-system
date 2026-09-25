#pragma once

#include <string>
#include <vector>

// ResourceConverter convert <gameDir> <outDir> [--asset vehicles/<name>]... [--verify]
// args excludes the program name and the command word.
int RunConvert(const std::vector<std::wstring>& args);
