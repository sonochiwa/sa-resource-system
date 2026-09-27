#pragma once

#include <string>
#include <vector>

// ResourceConverter validate <path> [--game <dir>] [--base <dir>] [--verbose]
// Checks a mod folder, a zip mod, the mods of a game directory, one asset
// folder or one glb against the format without the game. Exit code 0 when
// nothing the loader would reject was found, else 1.
// args excludes the program name and the command word.
int RunValidate(const std::vector<std::wstring>& args);
