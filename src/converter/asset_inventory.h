#pragma once

#include "converter/format_stats.h"
#include "converter/librw_session.h"
#include "converter/rw_scan.h"

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

// Every DFF and TXD of the game, read once: chunk walk results and librw load
// results side by side, plus the results of the tool's own parsers over the
// DFF plugin chunks, the COL files and the IFP files. Records keep archive
// priority order: gta3.img, gta_int.img, player.img, cutscene.img, then loose
// files under models.
struct ArchiveSummary {
    std::string name;
    bool found = false;
    std::string error;
    size_t entries = 0;
    std::map<std::string, size_t> byExtension;
};

struct DffRecord {
    std::string source;
    std::string name;
    uint64_t bytes = 0;
    uint32_t version = 0;
    std::vector<uint32_t> rootTypes;
    std::string scanError;
    std::vector<TextureReference> textureRefs;
    LibrwClumpLoad librw;
};

struct TxdRecord {
    std::string source;
    std::string name;
    uint64_t bytes = 0;
    uint32_t version = 0;
    std::string scanError;
    std::vector<NativeTexture> textures;
    LibrwTxdLoad librw;
};

struct Inventory {
    std::vector<ArchiveSummary> archives;
    std::vector<DffRecord> dffs;
    std::vector<TxdRecord> txds;
    ChunkCounters dffChunks;
    ChunkCounters txdChunks;
    std::map<ChunkPair, PluginSupport> pluginSupport;
    FormatStats formats;
    std::vector<std::string> readErrors;
};

bool BuildInventory(const std::filesystem::path& gameDir, Inventory& inventory,
                    std::string& error);
