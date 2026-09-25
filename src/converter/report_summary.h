#pragma once

#include "converter/asset_inventory.h"
#include "converter/rw_scan.h"

#include <cstdint>
#include <map>
#include <string>

// Totals and labels shared by the Markdown and JSON reports.
struct LoadTotals {
    size_t files = 0;
    size_t scanErrors = 0;
    size_t librwLoaded = 0;
    size_t librwFailed = 0;
    size_t librwWithMessages = 0;
    std::map<std::string, size_t> filesBySource;
};

struct ReportSummary {
    LoadTotals dff;
    LoadTotals txd;
    size_t nativeTextures = 0;
    size_t texturesDecoded = 0;
    size_t texturesDecodeFailed = 0;
    size_t texturesPaletteExpanded = 0;
    size_t materialReferences = 0;
};

ReportSummary SummarizeInventory(const Inventory& inventory);

// "DXT1", "A8R8G8B8", "PAL8/8888" and similar, from the texture native header.
std::string DescribeTextureFormat(const NativeTexture& texture);

std::string FormatMebibytes(uint64_t bytes);

// Whether librw reads a plugin chunk or skips it, in report wording.
const char* PluginSupportName(PluginSupport support);
