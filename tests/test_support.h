#pragma once

#include <string>
#include <utility>
#include <vector>

namespace registry {
class AssetRegistry;
}  // namespace registry

// Helpers for the unit tests of the virtual file system and the registry,
// which run without the game.
namespace tests {

// Records a failed expectation; the run exits non-zero when any failed.
void Check(bool ok, const std::string& what);
int FailureCount();

// Whether one of the notes contains the text.
bool HasNote(const std::vector<std::string>& notes, const std::string& text);

// A fresh directory under %TEMP%; RemoveTemporaryDirectories deletes all.
std::wstring TemporaryDirectory(const wchar_t* name);
void RemoveTemporaryDirectories();

void WriteFile(const std::wstring& path, const std::string& contents);
std::string ReadFile(const std::wstring& path);
bool Exists(const std::wstring& path);

// Writes a zip with the given (name, contents) entries; level 0 stores,
// higher levels deflate.
bool WriteZip(const std::wstring& path,
              const std::vector<std::pair<std::string, std::string>>& entries, int level);

// A minimal glb holding only a JSON chunk.
std::string MakeGlb(const std::string& json);

// A glb with a JSON and a BIN chunk; buffer 0 is the BIN chunk.
std::string MakeGlb(const std::string& json, const std::string& binary);

// A glb whose only node is the root of an asset: its extras.gtasa hold the
// role and the members of `data`, the asset data (format.md 4). `members`
// adds top-level members of the document.
std::string AssetGlb(const std::string& data, const std::string& members = std::string());

// Builds the registry of a game directory as the plugin does, from its
// layers, the index cache and mods\ids.json, and saves both.
void BuildRegistry(const std::wstring& game, registry::AssetRegistry& assets,
                   std::vector<std::string>& notes);

}  // namespace tests
