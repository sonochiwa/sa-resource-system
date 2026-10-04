#include "converter/convert/carmods_file.h"

#include "converter/ascii_text.h"

#include <algorithm>
#include <cstring>
#include <iterator>
#include <utility>

namespace convert {

namespace {

// fgets into CFileLoader::ms_line (char[512]) reads at most 511 characters.
constexpr size_t kReadLength = 511;
// Text mode ends the file at Ctrl+Z.
constexpr char kEndOfFile = '\x1A';
constexpr const char* kUniversalParts[] = {"hydralics", "stereo"};
// The section words LoadVehicleUpgrades compares the start of a line with.
constexpr std::pair<const char*, CarModsSection> kSections[] = {
    {"link", CarModsSection::kLink},
    {"mods", CarModsSection::kMods},
    {"wheel", CarModsSection::kWheel},
};

// LoadLine: the line ends at a NUL, characters below a space and commas
// become spaces, and the line starts at its first character above a space.
std::string Sanitize(const std::string& read) {
    std::string line = read.substr(0, read.find('\0'));
    for (char& c : line) {
        c = static_cast<unsigned char>(c) < ' ' || c == ',' ? ' ' : c;
    }
    const size_t start = line.find_first_not_of(' ');
    return start == std::string::npos ? std::string() : line.substr(start);
}

bool StartsWith(const std::string& line, const char* word) {
    return line.compare(0, std::strlen(word), word) == 0;
}

bool IsUniversal(const std::string& name) {
    const std::string lower = ToLowerAscii(name);
    return lower == kUniversalParts[0] || lower == kUniversalParts[1];
}

}

std::vector<CarModsLine> ReadCarModsLines(const std::vector<std::string>& fileLines) {
    std::vector<CarModsLine> result;
    bool inSection = false;
    CarModsSection section = CarModsSection::kLink;
    for (size_t index = 0; index < fileLines.size(); ++index) {
        std::string text = fileLines[index];
        const size_t end = text.find(kEndOfFile);
        const bool last = end != std::string::npos;
        text = last ? text.substr(0, end) : text;
        // Text mode reads CR LF as LF.
        if (!last && !text.empty() && text.back() == '\r') {
            text.pop_back();
        }
        text += last ? "" : "\n";
        for (size_t at = 0; at < text.size(); at += kReadLength) {
            const std::string line = Sanitize(text.substr(at, kReadLength));
            if (line.empty() || line[0] == '#') {
                continue;
            }
            if (!inSection) {
                for (const auto& [word, kind] : kSections) {
                    if (!inSection && StartsWith(line, word)) {
                        inSection = true;
                        section = kind;
                    }
                }
                continue;
            }
            if (StartsWith(line, "end")) {
                inSection = false;
                continue;
            }
            result.push_back({section, index + 1, SplitFields(line)});
        }
        if (last) {
            break;
        }
    }
    return result;
}

std::map<std::string, std::vector<std::string>> VehicleUpgradeLists(
    const std::vector<CarModsLine>& lines) {
    std::map<std::string, std::vector<std::string>> lists;
    for (const CarModsLine& line : lines) {
        if (line.section != CarModsSection::kMods) {
            continue;
        }
        std::vector<std::string> written(line.fields.begin() + 1, line.fields.end());
        written.insert(written.end(), std::begin(kUniversalParts), std::end(kUniversalParts));
        std::vector<std::string>& list = lists[ToLowerAscii(line.fields[0])];
        if (list.size() < written.size()) {
            list.resize(written.size());
        }
        std::copy(written.begin(), written.end(), list.begin());
    }
    return lists;
}

std::vector<std::string> AssetUpgradeList(const std::vector<std::string>& gameList, bool& exact) {
    std::vector<std::string> parts;
    for (const std::string& entry : gameList) {
        if (!IsUniversal(entry)) {
            parts.push_back(entry);
        }
    }
    std::vector<std::string> loaded = parts;
    loaded.insert(loaded.end(), std::begin(kUniversalParts), std::end(kUniversalParts));
    exact = loaded.size() == gameList.size();
    for (size_t i = 0; exact && i < loaded.size(); ++i) {
        exact = ToLowerAscii(loaded[i]) == ToLowerAscii(gameList[i]);
    }
    if (parts.empty()) {
        parts.assign(std::begin(kUniversalParts), std::end(kUniversalParts));
    }
    return parts;
}

}
