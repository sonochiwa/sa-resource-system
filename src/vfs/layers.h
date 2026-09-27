#pragma once

#include <string>
#include <vector>

// The layers of the virtual file system (format.md 2.3): content\base, then
// every mod folder or zip under mods\, lowest priority first.
namespace vfs {

struct Layer {
    // "base", a mod folder name or a zip file name.
    std::string name;
    // The directory whose contents are the layer's logical paths. For a zip
    // this is its extraction under cache\mods.
    std::wstring root;
};

// A mod found under mods\: a folder, or a zip before extraction.
struct ModSource {
    std::string name;
    std::wstring path;
    bool zip = false;
};

// Orders mods by mods\load-order.json: listed mods first, in the listed
// order, then unlisted mods alphabetically (ordinal, case-insensitive).
// Without an order file (order == nullptr) all mods load alphabetically. A
// folder and a zip with the same name are both dropped. Notes explain every
// warning and error.
std::vector<ModSource> OrderMods(std::vector<ModSource> found,
                                 const std::vector<std::string>* order,
                                 std::vector<std::string>& notes);

// Reads mods\load-order.json: {"order": ["modA", "modB.zip"]}. Returns false
// when the file is absent or unusable (a note says which).
bool ReadLoadOrder(const std::wstring& path, std::vector<std::string>& order,
                   std::vector<std::string>& notes);

// The mod root of an extracted zip: its only directory when the zip's root
// holds exactly one directory and no files, else the extraction itself.
std::wstring ZipModRoot(const std::wstring& directory);

// Finds content\base and the mods of a game directory and extracts zip mods
// into cacheDirectory\mods. Returns the layers lowest first.
std::vector<Layer> DiscoverLayers(const std::wstring& gameDirectory,
                                  const std::wstring& cacheDirectory,
                                  std::vector<std::string>& notes);

}  // namespace vfs
