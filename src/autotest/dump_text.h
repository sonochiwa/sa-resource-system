#pragma once

#include "game/rw_types.h"

#include <cstdint>
#include <string>
#include <vector>

// Text forms shared by the model dumps. Values the game stores are printed
// exactly, so a comparison script decides the tolerance; averages are rounded.
namespace autotest {

using Lines = std::vector<std::string>;

std::string Format(const char* format, ...);
// Three decimals; -0.000 prints as 0.000.
std::string Number(double value);
// Five decimals, for averages over many vertices.
std::string Precise(double value);
// Nine significant digits, which read back as the same float.
std::string Exact(float value);
std::string Vector(const game::RwV3d& vector);
std::string ExactVector(const game::RwV3d& vector);
// FNV-1a over the bytes of a string, continuing from the given hash.
uint64_t Hash64(const std::string& bytes, uint64_t hash = 0xCBF29CE484222325ull);
std::string HashText(uint64_t hash);
void Indent(Lines& lines, const Lines& block, const std::string& prefix);
// Writes each line to the log.
void Emit(const Lines& lines);

}  // namespace autotest
