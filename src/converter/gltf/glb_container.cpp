#include "converter/gltf/glb_container.h"

namespace gltf {

namespace {

constexpr uint32_t kGlbMagic = 0x46546C67;
constexpr uint32_t kGlbVersion = 2;
constexpr uint32_t kChunkJson = 0x4E4F534A;
constexpr uint32_t kChunkBinary = 0x004E4942;
constexpr size_t kGlbHeaderSize = 12;
constexpr size_t kChunkHeaderSize = 8;

void AppendU32(std::vector<uint8_t>& out, uint32_t value) {
    const uint8_t* bytes = reinterpret_cast<const uint8_t*>(&value);
    out.insert(out.end(), bytes, bytes + sizeof(value));
}

}

std::vector<uint8_t> BuildGlbContainer(const std::string& json,
                                       const std::vector<uint8_t>& binary) {
    const size_t jsonLength = (json.size() + 3) / 4 * 4;
    const size_t binaryLength = (binary.size() + 3) / 4 * 4;
    size_t total = kGlbHeaderSize + kChunkHeaderSize + jsonLength;
    if (!binary.empty()) {
        total += kChunkHeaderSize + binaryLength;
    }
    std::vector<uint8_t> out;
    out.reserve(total);
    AppendU32(out, kGlbMagic);
    AppendU32(out, kGlbVersion);
    AppendU32(out, static_cast<uint32_t>(total));
    AppendU32(out, static_cast<uint32_t>(jsonLength));
    AppendU32(out, kChunkJson);
    out.insert(out.end(), json.begin(), json.end());
    out.resize(out.size() + jsonLength - json.size(), ' ');
    if (!binary.empty()) {
        AppendU32(out, static_cast<uint32_t>(binaryLength));
        AppendU32(out, kChunkBinary);
        out.insert(out.end(), binary.begin(), binary.end());
        out.resize(out.size() + binaryLength - binary.size(), 0);
    }
    return out;
}

}
