#include "clothes/clothes_keys.h"

#include "core/patch.h"
#include "game/clothes_addresses.h"

#include <array>
#include <cstring>

namespace clothes {
namespace {

constexpr uint32_t kPolynomial = 0xEDB88320u;
constexpr size_t kTableSize = 256;

constexpr std::array<uint32_t, kTableSize> BuildTable() {
    std::array<uint32_t, kTableSize> table{};
    for (uint32_t i = 0; i < kTableSize; ++i) {
        uint32_t value = i;
        for (int bit = 0; bit < 8; ++bit) {
            value = (value & 1u) != 0 ? kPolynomial ^ (value >> 1) : value >> 1;
        }
        table[i] = value;
    }
    return table;
}

constexpr std::array<uint32_t, kTableSize> kTable = BuildTable();

uint32_t Step(uint32_t key, char c) {
    return kTable[(static_cast<uint8_t>(c) ^ key) & 0xFFu] ^ (key >> 8);
}

char Upper(char c) {
    return c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c;
}

}  // namespace

uint32_t UppercaseKey(std::string_view name) {
    uint32_t key = 0xFFFFFFFFu;
    for (const char c : name) {
        key = Step(key, Upper(c));
    }
    return key;
}

uint32_t AppendKey(uint32_t key, std::string_view text) {
    for (const char c : text) {
        key = Step(key, c);
    }
    return key;
}

uint32_t ModelFileKey(std::string_view name) {
    return AppendKey(UppercaseKey(name), ".DFF");
}

uint32_t TextureFileKey(std::string_view name) {
    return AppendKey(UppercaseKey(name), ".TXD");
}

bool GameKeyTableMatches() {
    const auto address = static_cast<uintptr_t>(game::kKeyTable);
    return core::IsReadable(address, sizeof(kTable)) &&
           std::memcmp(reinterpret_cast<const void*>(address), kTable.data(), sizeof(kTable)) == 0;
}

}  // namespace clothes
