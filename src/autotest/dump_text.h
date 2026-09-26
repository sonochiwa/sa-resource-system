#pragma once

#include "game/rw_types.h"

#include <string>
#include <vector>

// Text forms shared by the model dumps. Numbers are rounded so that dumps of
// a DFF and of a glb build compare line by line.
namespace autotest {

using Lines = std::vector<std::string>;

std::string Format(const char* format, ...);
// Three decimals; -0.000 prints as 0.000.
std::string Number(double value);
// Five decimals, for averages over many vertices.
std::string Precise(double value);
std::string Vector(const game::RwV3d& vector);
void Indent(Lines& lines, const Lines& block, const std::string& prefix);
// Writes each line to the log.
void Emit(const Lines& lines);

}  // namespace autotest
