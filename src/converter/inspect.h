#pragma once

#include <filesystem>

// The inspect command: measures the game's DFF and TXD assets and writes
// report.md and report.json into outDir. Returns the process exit code.
int RunInspect(const std::filesystem::path& gameDir, const std::filesystem::path& outDir);
