#pragma once

#include "converter/validate/report.h"

#include <cstdint>
#include <string>
#include <vector>

// The DDS that comes with a PNG (format.md 13.1), judged the way the loader
// decides whether to take it.
namespace validate {

// compression and mipmaps are what the PNG loads with (its texture hints or
// settings); a normal map never takes a DDS. True when the loader takes it.
bool CheckDds(Report& report, const std::string& subject, const std::vector<uint8_t>& png,
              const std::vector<uint8_t>& dds, const std::string& compression, bool mipmaps,
              bool normalMap);

}  // namespace validate
