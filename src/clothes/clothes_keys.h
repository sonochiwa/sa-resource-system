#pragma once

#include <cstdint>
#include <string_view>

// The keys CClothesBuilder finds clothes by: CKeyGen's CRC-32 of the item
// name, upper-cased and without the final inversion, extended by the file
// extension it looks up in player.img.
namespace clothes {

uint32_t UppercaseKey(std::string_view name);
uint32_t AppendKey(uint32_t key, std::string_view text);

// The key of <name>.DFF and <name>.TXD in the builder's directory.
uint32_t ModelFileKey(std::string_view name);
uint32_t TextureFileKey(std::string_view name);

// True when the game's CKeyGen table is the CRC-32 table these keys use.
bool GameKeyTableMatches();

}  // namespace clothes
