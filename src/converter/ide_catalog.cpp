#include "converter/ide_catalog.h"

#include "converter/ascii_text.h"
#include "converter/file_io.h"

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <string_view>

namespace {

// The game reads default.dat first, then gta.dat; IDE lines load in that order.
constexpr const char* kDatFiles[] = {"data/default.dat", "data/gta.dat"};

// Loaded through default.dat in the stock game; listed so a missing line in a
// modified default.dat still keeps vehicles, peds and weapons in the catalog.
constexpr const char* kRequiredIdeFiles[] = {"data/default.ide", "data/vehicles.ide",
                                             "data/peds.ide"};

constexpr const char* kModelSections[] = {"objs", "tobj", "anim", "cars", "peds", "weap", "hier"};

// Reading a cars line sets the vehicle TXD's parent to the shared vehicle.txd
// slot (CFileLoader::LoadVehicleObject).
constexpr const char* kVehicleTxd = "vehicle";

std::string NormalizeRelative(std::string_view path) {
    std::string result = ToLowerAscii(path);
    std::replace(result.begin(), result.end(), '\\', '/');
    return result;
}

bool IsModelSection(const std::string& section) {
    return std::find_if(std::begin(kModelSections), std::end(kModelSections),
                        [&](const char* name) { return section == name; }) !=
           std::end(kModelSections);
}

bool ReadLines(const std::filesystem::path& path, std::vector<std::string>& lines,
               std::string& error) {
    std::vector<uint8_t> bytes;
    if (!ReadFileBytes(path, bytes, error)) {
        return false;
    }
    std::string current;
    for (uint8_t byte : bytes) {
        if (byte == '\n') {
            lines.push_back(current);
            current.clear();
        } else {
            current.push_back(static_cast<char>(byte));
        }
    }
    if (!current.empty()) {
        lines.push_back(current);
    }
    return true;
}

void AddIdeFile(std::vector<std::string>& files, const std::string& relative) {
    const std::string normalized = NormalizeRelative(relative);
    if (std::find(files.begin(), files.end(), normalized) == files.end()) {
        files.push_back(normalized);
    }
}

bool CollectIdeFiles(const std::filesystem::path& gameDir, std::vector<std::string>& files,
                     std::string& error) {
    for (const char* datFile : kDatFiles) {
        std::vector<std::string> lines;
        if (!ReadLines(gameDir / std::filesystem::u8path(datFile), lines, error)) {
            return false;
        }
        for (const std::string& line : lines) {
            const std::vector<std::string> fields = SplitFields(line);
            if (fields.size() >= 2 && ToLowerAscii(fields[0]) == "ide") {
                AddIdeFile(files, fields[1]);
            }
        }
    }
    for (const char* required : kRequiredIdeFiles) {
        AddIdeFile(files, required);
    }
    return true;
}

void ParseIdeLines(const std::vector<std::string>& lines, IdeCatalog& catalog) {
    std::string section;
    for (const std::string& rawLine : lines) {
        const std::string line = TrimAscii(std::string_view(rawLine).substr(0, rawLine.find('#')));
        if (line.empty()) {
            continue;
        }
        const std::vector<std::string> fields = SplitFields(line);
        if (fields.size() == 1) {
            const std::string word = ToLowerAscii(fields[0]);
            section = word == "end" ? std::string() : word;
            continue;
        }
        if (section == "txdp") {
            catalog.txdParents[ToLowerAscii(fields[0])] = ToLowerAscii(fields[1]);
            ++catalog.explicitParents;
        } else if (IsModelSection(section) && fields.size() >= 3) {
            IdeModel model{ToLowerAscii(fields[1]), ToLowerAscii(fields[2])};
            if (section == "cars") {
                catalog.txdParents[model.txd] = kVehicleTxd;
                ++catalog.vehicleParents;
            }
            catalog.models.push_back(std::move(model));
            ++catalog.modelsBySection[section];
        }
    }
}

}

bool LoadIdeCatalog(const std::filesystem::path& gameDir, IdeCatalog& catalog, std::string& error) {
    std::vector<std::string> files;
    if (!CollectIdeFiles(gameDir, files, error)) {
        return false;
    }
    for (const std::string& file : files) {
        std::vector<std::string> lines;
        std::string readError;
        if (!ReadLines(gameDir / std::filesystem::u8path(file), lines, readError)) {
            catalog.missingFiles.push_back(file);
            continue;
        }
        catalog.files.push_back(file);
        ParseIdeLines(lines, catalog);
    }
    return true;
}
