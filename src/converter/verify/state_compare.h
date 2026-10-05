#pragma once

#include "converter/verify/model_state.h"

#include <string>
#include <vector>

namespace verify {

struct CompareReport {
    // One line per difference between the vanilla model and the glb.
    std::vector<std::string> differences;
    // Differences that change no engine-visible data or that a known tool
    // behaviour causes, one line each with the reason.
    std::vector<std::string> explained;
    // What was compared, one line per area.
    std::vector<std::string> summary;
};

void CompareStates(const ModelState& reference, const ModelState& converted,
                   CompareReport& report);

// Two lists of canonical text, in order or sorted first: the first few
// positions that differ, and a summary line with both counts.
void CompareLines(const char* what, std::vector<std::string> reference,
                  std::vector<std::string> converted, bool ordered, CompareReport& report);

// Geometry of one frame: flags, welded vertices, triangles with their
// materials, and the used material set.
void CompareGeometry(const std::string& frame, const GeometryState& reference,
                     const GeometryState& converted, CompareReport& report);

}
