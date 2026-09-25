#include "converter/rw_scan.h"

#include "converter/ascii_text.h"
#include "converter/binary.h"
#include "converter/rw_ids.h"

#include <algorithm>

namespace {

constexpr size_t kChunkHeaderSize = 12;
constexpr int kMaxDepth = 32;

constexpr uint32_t kPlatformD3d8 = 8;
constexpr uint32_t kPlatformD3d9 = 9;

// PC texture native struct: platform, filter flags, name[32], mask[32], raster
// format, D3D format (Direct3D 9) or alpha flag (Direct3D 8), width, height,
// depth, level count, raster type, then compression flags.
constexpr size_t kPcNativeHeaderSize = 88;
constexpr size_t kNativeNameOffset = 8;
constexpr size_t kNativeMaskOffset = 40;
constexpr size_t kNativeNameSize = 32;
constexpr size_t kNativeRasterFormatOffset = 72;
constexpr size_t kNativeD3dFormatOffset = 76;
constexpr size_t kNativeWidthOffset = 80;
constexpr size_t kNativeHeightOffset = 82;
constexpr size_t kNativeDepthOffset = 84;
constexpr size_t kNativeLevelsOffset = 85;
constexpr size_t kNativeFlagsOffset = 87;
// Direct3D 9 natives set this flag when the D3D format is a DXT FourCC.
constexpr uint8_t kD3d9CompressedFlag = 0x08;

// Specular Material plugin data: float level, then a 24-byte texture name.
constexpr size_t kSpecularNameOffset = 4;
constexpr size_t kSpecularNameSize = 24;

// Material Effects per-effect type codes as stored in the plugin data.
constexpr uint32_t kEffectNone = 0;
constexpr uint32_t kEffectBumpMap = 1;
constexpr uint32_t kEffectEnvMap = 2;
constexpr uint32_t kEffectDual = 4;
constexpr uint32_t kEffectUvTransform = 5;

struct ChunkHeader {
    uint32_t type = 0;
    uint32_t size = 0;
    uint32_t libraryId = 0;
};

bool IsContainer(uint32_t type) {
    switch (type) {
    case kChunkCamera:
    case kChunkMaterial:
    case kChunkMaterialList:
    case kChunkWorld:
    case kChunkFrameList:
    case kChunkGeometry:
    case kChunkClump:
    case kChunkLight:
    case kChunkAtomic:
    case kChunkTexDictionary:
    case kChunkGeometryList:
    case kChunkUvAnimDictionary:
        return true;
    default:
        return false;
    }
}

class Walker {
public:
    Walker(const std::vector<uint8_t>& data, ScanResult& output) : bytes(data), result(output) {}

    bool ReadHeader(size_t offset, size_t end, ChunkHeader& header);
    bool WalkChunk(size_t offset, const ChunkHeader& header, uint32_t parent, TextureRole role);

private:
    bool Fail(size_t offset, const std::string& message);
    void Count(uint32_t parent, const ChunkHeader& header);
    bool WalkChildren(size_t begin, size_t end, uint32_t parent, TextureRole role);
    bool WalkExtension(size_t begin, size_t end, uint32_t owner);
    bool WalkTexture(size_t begin, size_t end, uint32_t parent, TextureRole role);
    bool WalkNativeTexture(size_t begin, size_t end, uint64_t chunkBytes);
    bool WalkMaterialEffects(size_t begin, size_t end);
    bool WalkOptionalTexture(size_t& offset, size_t end, TextureRole role);
    void ReadSpecular(size_t begin, size_t end);
    void ReadNativeHeader(size_t begin, size_t size, NativeTexture& native) const;

    const std::vector<uint8_t>& bytes;
    ScanResult& result;
    int depth = 0;
};

bool Walker::Fail(size_t offset, const std::string& message) {
    if (result.ok) {
        result.ok = false;
        result.error = message + " at offset " + FormatHex(static_cast<uint32_t>(offset), 1);
    }
    return false;
}

bool Walker::ReadHeader(size_t offset, size_t end, ChunkHeader& header) {
    if (end - offset < kChunkHeaderSize) {
        return Fail(offset, "truncated chunk header");
    }
    const uint8_t* data = bytes.data() + offset;
    header.type = ReadValue<uint32_t>(data);
    header.size = ReadValue<uint32_t>(data + 4);
    header.libraryId = ReadValue<uint32_t>(data + 8);
    if (header.size > end - offset - kChunkHeaderSize) {
        return Fail(offset, "chunk " + ChunkLabel(header.type) + " of " +
                                std::to_string(header.size) + " bytes overruns its parent");
    }
    return true;
}

void Walker::Count(uint32_t parent, const ChunkHeader& header) {
    ChunkCounters& counters = result.counters;
    ++counters.byType[header.type];
    ++counters.byParent[{parent, header.type}];
    ++counters.versions[DecodeLibraryVersion(header.libraryId)];
}

bool Walker::WalkChunk(size_t offset, const ChunkHeader& header, uint32_t parent,
                       TextureRole role) {
    Count(parent, header);
    const size_t begin = offset + kChunkHeaderSize;
    const size_t end = begin + header.size;
    switch (header.type) {
    case kChunkExtension:
        return WalkExtension(begin, end, parent);
    case kChunkTexture:
        return WalkTexture(begin, end, parent, role);
    case kChunkTextureNative:
        return WalkNativeTexture(begin, end, kChunkHeaderSize + uint64_t{header.size});
    default:
        return IsContainer(header.type) ? WalkChildren(begin, end, header.type, role) : true;
    }
}

bool Walker::WalkChildren(size_t begin, size_t end, uint32_t parent, TextureRole role) {
    if (depth >= kMaxDepth) {
        return Fail(begin, "chunks nested deeper than " + std::to_string(kMaxDepth) + " levels");
    }
    ++depth;
    bool ok = true;
    size_t offset = begin;
    while (ok && offset < end) {
        ChunkHeader header;
        ok = ReadHeader(offset, end, header) && WalkChunk(offset, header, parent, role);
        offset += kChunkHeaderSize + header.size;
    }
    --depth;
    return ok;
}

bool Walker::WalkExtension(size_t begin, size_t end, uint32_t owner) {
    size_t offset = begin;
    while (offset < end) {
        ChunkHeader header;
        if (!ReadHeader(offset, end, header)) {
            return false;
        }
        Count(kChunkExtension, header);
        ++result.counters.plugins[{owner, header.type}];
        const size_t dataBegin = offset + kChunkHeaderSize;
        const size_t dataEnd = dataBegin + header.size;
        bool ok = true;
        if (owner == kChunkMaterial && header.type == kPluginMaterialEffects) {
            ok = WalkMaterialEffects(dataBegin, dataEnd);
        } else if (owner == kChunkMaterial && header.type == kPluginSpecularMaterial) {
            ReadSpecular(dataBegin, dataEnd);
        } else if (header.type == kPluginUvAnimation) {
            ok = WalkChildren(dataBegin, dataEnd, header.type, TextureRole::Material);
        }
        if (!ok) {
            return false;
        }
        offset = dataEnd;
    }
    return true;
}

bool Walker::WalkTexture(size_t begin, size_t end, uint32_t parent, TextureRole role) {
    if (!WalkChildren(begin, end, kChunkTexture, role)) {
        return false;
    }
    // The children are validated above, so the headers can be read directly.
    TextureReference reference;
    reference.role = role;
    int strings = 0;
    for (size_t offset = begin; offset < end && strings < 2;) {
        const uint32_t type = ReadValue<uint32_t>(bytes.data() + offset);
        const uint32_t size = ReadValue<uint32_t>(bytes.data() + offset + 4);
        if (type == kChunkString) {
            std::string text = ReadFixedString(bytes.data() + offset + kChunkHeaderSize, size);
            (strings == 0 ? reference.name : reference.mask) = std::move(text);
            ++strings;
        }
        offset += kChunkHeaderSize + size;
    }
    if (parent == kChunkMaterial || parent == kPluginMaterialEffects) {
        result.textureRefs.push_back(std::move(reference));
    }
    return true;
}

bool Walker::WalkNativeTexture(size_t begin, size_t end, uint64_t chunkBytes) {
    if (!WalkChildren(begin, end, kChunkTextureNative, TextureRole::Material)) {
        return false;
    }
    NativeTexture native;
    native.storedBytes = chunkBytes;
    if (end - begin >= kChunkHeaderSize &&
        ReadValue<uint32_t>(bytes.data() + begin) == kChunkStruct) {
        const uint32_t size = ReadValue<uint32_t>(bytes.data() + begin + 4);
        ReadNativeHeader(begin + kChunkHeaderSize, size, native);
    }
    result.nativeTextures.push_back(std::move(native));
    return true;
}

void Walker::ReadNativeHeader(size_t begin, size_t size, NativeTexture& native) const {
    const uint8_t* data = bytes.data() + begin;
    if (size < 4) {
        return;
    }
    native.platform = ReadValue<uint32_t>(data);
    if ((native.platform != kPlatformD3d8 && native.platform != kPlatformD3d9) ||
        size < kPcNativeHeaderSize) {
        return;
    }
    native.name = ReadFixedString(data + kNativeNameOffset, kNativeNameSize);
    native.mask = ReadFixedString(data + kNativeMaskOffset, kNativeNameSize);
    native.rasterFormat = ReadValue<uint32_t>(data + kNativeRasterFormatOffset);
    native.d3dFormat = ReadValue<uint32_t>(data + kNativeD3dFormatOffset);
    native.width = ReadValue<uint16_t>(data + kNativeWidthOffset);
    native.height = ReadValue<uint16_t>(data + kNativeHeightOffset);
    native.depth = data[kNativeDepthOffset];
    native.levels = data[kNativeLevelsOffset];
    const uint8_t flags = data[kNativeFlagsOffset];
    native.compressed =
        native.platform == kPlatformD3d9 ? (flags & kD3d9CompressedFlag) != 0 : flags != 0;
}

bool Walker::WalkMaterialEffects(size_t begin, size_t end) {
    if (end - begin < 4) {
        return Fail(begin, "material effects data shorter than its type field");
    }
    size_t offset = begin + 4;
    for (int i = 0; i < 2; ++i) {
        if (end - offset < 4) {
            return Fail(offset, "material effects data ends before effect " + std::to_string(i));
        }
        const uint32_t effect = ReadValue<uint32_t>(bytes.data() + offset);
        offset += 4;
        // Each effect stores its scalar parameters before the optional textures:
        // bump map one float, env map a float and a flag, dual two blend modes.
        const size_t parameters = effect == kEffectBumpMap ? 4 : 8;
        if ((effect == kEffectBumpMap || effect == kEffectEnvMap || effect == kEffectDual) &&
            end - offset < parameters) {
            return Fail(offset, "material effect parameters are truncated");
        }
        bool ok = true;
        if (effect == kEffectBumpMap) {
            offset += parameters;
            ok = WalkOptionalTexture(offset, end, TextureRole::MatFxBumpMap) &&
                 WalkOptionalTexture(offset, end, TextureRole::MatFxBumpMap);
        } else if (effect == kEffectEnvMap) {
            offset += parameters;
            ok = WalkOptionalTexture(offset, end, TextureRole::MatFxEnvMap);
        } else if (effect == kEffectDual) {
            offset += parameters;
            ok = WalkOptionalTexture(offset, end, TextureRole::MatFxDual);
        } else if (effect != kEffectNone && effect != kEffectUvTransform) {
            return Fail(offset, "unknown material effect " + std::to_string(effect));
        }
        if (!ok) {
            return false;
        }
    }
    return true;
}

bool Walker::WalkOptionalTexture(size_t& offset, size_t end, TextureRole role) {
    if (end - offset < 4) {
        return Fail(offset, "material effect texture flag is truncated");
    }
    const uint32_t present = ReadValue<uint32_t>(bytes.data() + offset);
    offset += 4;
    if (present == 0) {
        return true;
    }
    ChunkHeader header;
    if (!ReadHeader(offset, end, header)) {
        return false;
    }
    if (header.type != kChunkTexture) {
        return Fail(offset, "material effect texture is " + ChunkLabel(header.type));
    }
    Count(kPluginMaterialEffects, header);
    const size_t begin = offset + kChunkHeaderSize;
    offset = begin + header.size;
    return WalkTexture(begin, offset, kPluginMaterialEffects, role);
}

void Walker::ReadSpecular(size_t begin, size_t end) {
    if (end - begin <= kSpecularNameOffset) {
        return;
    }
    const size_t capacity = std::min(kSpecularNameSize, end - begin - kSpecularNameOffset);
    TextureReference reference;
    reference.name = ReadFixedString(bytes.data() + begin + kSpecularNameOffset, capacity);
    reference.role = TextureRole::Specular;
    if (!reference.name.empty()) {
        result.textureRefs.push_back(std::move(reference));
    }
}

}

ScanResult ScanRwFile(const std::vector<uint8_t>& bytes) {
    ScanResult result;
    Walker walker(bytes, result);
    size_t offset = 0;
    // IMG entries are padded to whole sectors with zeros, so a zero chunk type
    // after the last top-level chunk marks the end of the RenderWare data.
    while (bytes.size() - offset >= kChunkHeaderSize &&
           ReadValue<uint32_t>(bytes.data() + offset) != 0) {
        ChunkHeader header;
        if (!walker.ReadHeader(offset, bytes.size(), header)) {
            break;
        }
        if (result.rootTypes.empty()) {
            result.rootVersion = DecodeLibraryVersion(header.libraryId);
        }
        result.rootTypes.push_back(header.type);
        if (!walker.WalkChunk(offset, header, kNoParent, TextureRole::Material)) {
            break;
        }
        offset += kChunkHeaderSize + header.size;
    }
    if (result.rootTypes.empty() && result.ok) {
        result.ok = false;
        result.error = "no RenderWare chunk at the start of the file";
    }
    return result;
}

void MergeCounters(ChunkCounters& total, const ChunkCounters& file) {
    for (const auto& [key, count] : file.byType) {
        total.byType[key] += count;
    }
    for (const auto& [key, count] : file.byParent) {
        total.byParent[key] += count;
    }
    for (const auto& [key, count] : file.plugins) {
        total.plugins[key] += count;
        ++total.pluginFiles[key];
    }
    for (const auto& [key, count] : file.versions) {
        total.versions[key] += count;
    }
}

const char* TextureRoleName(TextureRole role) {
    switch (role) {
    case TextureRole::Material:
        return "material";
    case TextureRole::MatFxBumpMap:
        return "matfx bump map";
    case TextureRole::MatFxEnvMap:
        return "matfx env map";
    case TextureRole::MatFxDual:
        return "matfx dual";
    case TextureRole::Specular:
        return "specular";
    }
    return "unknown";
}
