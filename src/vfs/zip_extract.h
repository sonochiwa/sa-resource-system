#pragma once

#include <string>

// Zip mods are extracted once into the cache, so every loader reads a zip
// asset from a plain file exactly like a folder asset.
namespace vfs {

// Extracts the stored and deflated entries of zipPath into targetDirectory.
// Skips the work when targetDirectory.stamp records the zip's current size
// and write time. Entry names that leave the directory are rejected.
bool ExtractZip(const std::wstring& zipPath, const std::wstring& targetDirectory,
                std::string& error);

}  // namespace vfs
