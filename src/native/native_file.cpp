#include "native/native_file.h"

#include <cstring>

namespace native {
namespace {

// "RSCK", then the kind, the check block size and the payload size.
constexpr char kMagic[4] = {'R', 'S', 'C', 'K'};
constexpr size_t kHeaderSize = 16;

uint32_t ReadU32(const uint8_t* data) {
    uint32_t value = 0;
    std::memcpy(&value, data, sizeof(value));
    return value;
}

void AppendU32(std::vector<uint8_t>& out, uint32_t value) {
    const auto* bytes = reinterpret_cast<const uint8_t*>(&value);
    out.insert(out.end(), bytes, bytes + sizeof(value));
}

}  // namespace

bool IsNativeFile(const uint8_t* data, size_t size) {
    return data && size >= kHeaderSize && std::memcmp(data, kMagic, sizeof(kMagic)) == 0;
}

bool ReadNativeFile(const uint8_t* data, size_t size, FileView& view) {
    if (!IsNativeFile(data, size)) {
        return false;
    }
    const size_t checkSize = ReadU32(data + 8);
    const size_t payloadSize = ReadU32(data + 12);
    if (checkSize > size - kHeaderSize || payloadSize > size - kHeaderSize - checkSize) {
        return false;
    }
    view.kind = static_cast<Kind>(ReadU32(data + 4));
    view.check = data + kHeaderSize;
    view.checkSize = checkSize;
    view.payloadOffset = kHeaderSize + checkSize;
    view.payload = data + view.payloadOffset;
    view.payloadSize = payloadSize;
    return true;
}

std::vector<uint8_t> WriteNativeFile(Kind kind, const std::vector<uint8_t>& check,
                                     const std::vector<uint8_t>& payload) {
    std::vector<uint8_t> file(kMagic, kMagic + sizeof(kMagic));
    file.reserve(kHeaderSize + check.size() + payload.size());
    AppendU32(file, static_cast<uint32_t>(kind));
    AppendU32(file, static_cast<uint32_t>(check.size()));
    AppendU32(file, static_cast<uint32_t>(payload.size()));
    file.insert(file.end(), check.begin(), check.end());
    file.insert(file.end(), payload.begin(), payload.end());
    return file;
}

}  // namespace native
