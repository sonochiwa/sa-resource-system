#pragma once

#include "converter/ascii_text.h"

#include <string>
#include <string_view>
#include <vector>

namespace convert {

// Walks the non-comment lines of a sectioned data file (IDE, carcols.dat) in
// file order, handing visit the lower-case name of the section each line is
// in and the line's fields. visit returns false to stop. carmods.dat has a
// reader of its own (carmods_file.h).
template <typename Visit>
bool ForEachDataLine(const std::vector<std::string>& lines, Visit visit) {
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
        if (!visit(section, fields)) {
            return false;
        }
    }
    return true;
}

// The lines of the wanted section only.
template <typename Visit>
bool ForEachSectionLine(const std::vector<std::string>& lines, const std::string& wanted,
                        Visit visit) {
    return ForEachDataLine(lines, [&wanted, &visit](const std::string& section,
                                                    const std::vector<std::string>& fields) {
        return section != wanted || visit(fields);
    });
}

}
