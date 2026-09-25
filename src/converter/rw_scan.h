#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

// Walks a RenderWare binary stream (DFF or TXD) without librw, checking that
// every chunk fits inside its parent and collecting what later stages need.
enum class TextureRole {
    Material,
    MatFxBumpMap,
    MatFxEnvMap,
    MatFxDual,
    Specular,
};

struct TextureReference {
    std::string name;
    std::string mask;
    TextureRole role = TextureRole::Material;
};

// Header fields of a PC (Direct3D 8 or 9) texture native.
struct NativeTexture {
    std::string name;
    std::string mask;
    uint32_t platform = 0;
    uint32_t rasterFormat = 0;
    uint32_t d3dFormat = 0;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t depth = 0;
    uint32_t levels = 0;
    bool compressed = false;
    // The whole Texture Native chunk, header included.
    uint64_t storedBytes = 0;
};

using ChunkPair = std::pair<uint32_t, uint32_t>;

struct ChunkCounters {
    std::map<uint32_t, uint64_t> byType;
    // (parent chunk type, chunk type); top-level chunks use kNoParent.
    std::map<ChunkPair, uint64_t> byParent;
    // (owner chunk type, plugin id) for every chunk inside an Extension.
    std::map<ChunkPair, uint64_t> plugins;
    // Number of files that contain each (owner, plugin id) pair; filled by MergeCounters.
    std::map<ChunkPair, uint64_t> pluginFiles;
    std::map<uint32_t, uint64_t> versions;
};

struct ScanResult {
    bool ok = true;
    std::string error;
    std::vector<uint32_t> rootTypes;
    uint32_t rootVersion = 0;
    ChunkCounters counters;
    std::vector<TextureReference> textureRefs;
    std::vector<NativeTexture> nativeTextures;
};

ScanResult ScanRwFile(const std::vector<uint8_t>& bytes);

void MergeCounters(ChunkCounters& total, const ChunkCounters& file);

const char* TextureRoleName(TextureRole role);
