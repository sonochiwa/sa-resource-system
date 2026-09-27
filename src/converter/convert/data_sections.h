#pragma once

#include "converter/ascii_text.h"

#include <string>
#include <string_view>
#include <vector>

namespace convert {

// Walks the non-comment lines of a sectioned data file (IDE, carcols.dat,
// carmods.dat), handing the fields of each line of the wanted section to
// visit. visit returns false to stop.
template <typename Visit>
bool ForEachSectionLine(const std::vector<std::string>& lines, const std::string& wanted,
                        Visit visit) {
    std::string section;
    for (const std::string& raw : lines) {
        const std::string line = TrimAscii(std::string_view(raw).substr(0, raw.find('#')));
        if (line.empty()) {
            continue;
        }
        const std::vector<std::string> fields = SplitFields(line);
        if (fields.size() == 1) {
            const std::string word = ToLowerAscii(fields[0]);
            section = word == "end" ? std::string() : word;
            continue;
        }
        if (section == wanted && !visit(fields)) {
            return false;
        }
    }
    return true;
}

}
