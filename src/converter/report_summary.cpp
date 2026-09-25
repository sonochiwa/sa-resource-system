#include "converter/report_summary.h"

#include "converter/ascii_text.h"

#include <cstdio>

namespace {

constexpr uint32_t kPlatformD3d9 = 9;

// Raster format: pixel format in bits 8-11, palette flags above it.
constexpr uint32_t kRasterPixelMask = 0x0F00;
constexpr uint32_t kRasterPal8 = 0x2000;
constexpr uint32_t kRasterPal4 = 0x4000;

const char* RasterPixelName(uint32_t pixelFormat) {
    switch (pixelFormat) {
    case 0x0100:
        return "1555";
    case 0x0200:
        return "565";
    case 0x0300:
        return "4444";
    case 0x0400:
        return "LUM8";
    case 0x0500:
        return "8888";
    case 0x0600:
        return "888";
    case 0x0A00:
        return "555";
    default:
        return "default";
    }
}

const char* D3dFormatName(uint32_t format) {
    switch (format) {
    case 0x31545844:
        return "DXT1";
    case 0x32545844:
        return "DXT2";
    case 0x33545844:
        return "DXT3";
    case 0x34545844:
        return "DXT4";
    case 0x35545844:
        return "DXT5";
    case 20:
        return "R8G8B8";
    case 21:
        return "A8R8G8B8";
    case 22:
        return "X8R8G8B8";
    case 23:
        return "R5G6B5";
    case 24:
        return "X1R5G5B5";
    case 25:
        return "A1R5G5B5";
    case 26:
        return "A4R4G4B4";
    case 28:
        return "A8";
    case 41:
        return "P8";
    case 50:
        return "L8";
    default:
        return nullptr;
    }
}

void CountLoad(LoadTotals& totals, const std::string& source, const std::string& scanError,
               const LibrwLoad& librw) {
    ++totals.files;
    ++totals.filesBySource[source];
    totals.scanErrors += scanError.empty() ? 0 : 1;
    ++(librw.ok ? totals.librwLoaded : totals.librwFailed);
    totals.librwWithMessages += librw.ok && !librw.messages.empty() ? 1 : 0;
}

}

ReportSummary SummarizeInventory(const Inventory& inventory) {
    ReportSummary summary;
    for (const DffRecord& dff : inventory.dffs) {
        CountLoad(summary.dff, dff.source, dff.scanError, dff.librw);
        summary.materialReferences += dff.textureRefs.size();
    }
    for (const TxdRecord& txd : inventory.txds) {
        CountLoad(summary.txd, txd.source, txd.scanError, txd.librw);
        summary.nativeTextures += txd.textures.size();
        for (const LibrwTextureDecode& decode : txd.librw.textures) {
            ++(decode.ok ? summary.texturesDecoded : summary.texturesDecodeFailed);
            summary.texturesPaletteExpanded += decode.ok && decode.expandedPalette ? 1 : 0;
        }
    }
    return summary;
}

std::string DescribeTextureFormat(const NativeTexture& texture) {
    const std::string pixel = RasterPixelName(texture.rasterFormat & kRasterPixelMask);
    std::string palette;
    if ((texture.rasterFormat & kRasterPal8) != 0) {
        palette = "PAL8/";
    } else if ((texture.rasterFormat & kRasterPal4) != 0) {
        palette = "PAL4/";
    }
    if (texture.platform != kPlatformD3d9) {
        return "D3D" + std::to_string(texture.platform) + " " + palette + pixel +
               (texture.compressed ? " DXT" : "");
    }
    if (!palette.empty()) {
        return palette + pixel;
    }
    const char* name = D3dFormatName(texture.d3dFormat);
    return name != nullptr ? name : "D3DFMT " + FormatHex(texture.d3dFormat, 1);
}

std::string FormatMebibytes(uint64_t bytes) {
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%.1f MiB", static_cast<double>(bytes) / 1048576.0);
    return buffer;
}

const char* PluginSupportName(PluginSupport support) {
    switch (support) {
    case PluginSupport::Read:
        return "read";
    case PluginSupport::Skipped:
        return "skipped (unknown to librw)";
    case PluginSupport::NoPluginList:
        return "skipped (no librw plugin list for the owner)";
    }
    return "";
}
