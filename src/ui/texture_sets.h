#pragma once

#include "core/json.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// The PNG folders that replace the model-less texture dictionaries
// (format.md 2.2, 10.2): ui\... and textures\<name>\ directories of every
// content layer whose asset.json has type textureSet. A higher layer's
// folder replaces the whole folder of a lower one; a folder whose manifest
// is unusable falls back to the next lower layer (format.md 2.3). The
// manifest's legacyTxd names the vanilla dictionary the folder stands for.
namespace ui {

struct TextureFile {
    // The texture name: the file name without .png.
    std::string name;
    std::wstring path;
    uint64_t size = 0;
    // FILETIME of the last write.
    uint64_t writeTime = 0;
    // The DDS of the same name next to the PNG (format.md 13.1); empty path
    // without one.
    std::wstring ddsPath;
    uint64_t ddsSize = 0;
    uint64_t ddsWriteTime = 0;
};

struct TextureSet {
    // Logical path of the folder, e.g. ui/hud.
    std::string path;
    std::string layerName;
    // legacyTxd as a comparison key: lower case, '/' separators, e.g.
    // models/hud.txd or models/gta3.img/radar00.txd.
    std::string legacyKey;
    // For a dictionary streamed from an IMG archive, its slot name
    // (radar00); empty for one loaded by path.
    std::string slotName;
    core::JsonValue manifest;
    // The manifest as read, for the stamp of the cooked dictionary.
    std::string manifestText;
    std::vector<TextureFile> files;
};

// True for a logical path where the scan looks for texture sets: ui/<name>,
// ui/<group>/<name> and textures/<name>.
bool IsTextureSetLocation(std::string_view logicalPath);

// Reads one folder as the scan does. False with the reason the scan would
// skip it; texture names outside 1-31 characters are logged and left out.
bool ReadTextureSet(const std::wstring& directory, const std::string& path, TextureSet& set,
                    std::string& error);

// Scans the layers once. Runs on the initialization thread before the
// registry scan; the lookups below wait for it.
void ScanTextureSets(const std::wstring& gameDirectory);

// The set standing for a dictionary file (a path relative to the game
// directory, any case and separator), or nullptr. Waits for the scan.
const TextureSet* FindByFile(std::string_view relativePath);

// Every set of a streamed dictionary. Waits for the scan.
std::vector<const TextureSet*> StreamedSets();

// Every set of a dictionary the game loads by path. Waits for the scan.
std::vector<const TextureSet*> FileSets();

// The files of a loose logical path in every layer that has it, highest
// first, for files the game reads while RenderWare starts, long before the
// registry is ready (the grass models). Waits for the scan.
std::vector<std::wstring> FindEarlyFiles(std::string_view logicalPath);

}  // namespace ui
