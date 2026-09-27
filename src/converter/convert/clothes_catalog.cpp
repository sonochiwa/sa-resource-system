#include "converter/convert/clothes_catalog.h"

#include "converter/ascii_text.h"
#include "converter/file_io.h"

#include <algorithm>
#include <cstdlib>
#include <iterator>

namespace convert {

namespace {

constexpr const char* kPlayerArchive = "models/player.img";
constexpr const char* kShoppingFile = "data/shopping.dat";
constexpr const char* kClothesFile = "data/clothes.dat";

// The model part of each texture part (CClothes::GetTextureDependency);
// tattoos (4-12) have none.
constexpr const char* kTexturePartModels[] = {
    "torso", "head", "legs", "feet", nullptr,  nullptr,   nullptr, nullptr, nullptr,
    nullptr, nullptr, nullptr, nullptr, "necklace", "watch", "glasses", "hat", "extra1",
};

// CClothesBuilder::CreateSkinnedClump fills an empty torso, head, hands, legs
// or feet with the item of that name.
constexpr const char* kDefaultItems[] = {"torso", "head", "hands", "legs", "feet"};

std::vector<std::string> Fields(std::string line) {
    line.erase(std::min(line.find('#'), line.size()));
    std::vector<std::string> fields = SplitFields(line);
    for (std::string& field : fields) {
        field = ToLowerAscii(field);
    }
    return fields;
}

void AddTexture(ClothesUse& use, const std::string& texture) {
    if (texture != "-" &&
        std::find(use.textures.begin(), use.textures.end(), texture) == use.textures.end()) {
        use.textures.push_back(texture);
    }
}

bool IsPartNumber(const std::string& text, size_t& part) {
    char* end = nullptr;
    const long value = std::strtol(text.c_str(), &end, 10);
    if (text.empty() || *end != '\0' || value < 0 ||
        value >= static_cast<long>(std::size(kTexturePartModels))) {
        return false;
    }
    part = static_cast<size_t>(value);
    return true;
}

// Price lines: texture, GXT key, model, texture part, then the stats.
void ReadShopping(const std::vector<std::string>& lines, std::map<std::string, ClothesUse>& uses) {
    int depth = 0;
    bool prices = false;
    for (const std::string& line : lines) {
        const std::vector<std::string> fields = Fields(line);
        if (fields.empty()) {
            continue;
        }
        if (fields[0] == "section") {
            prices = prices || (depth == 0 && fields.size() > 1 && fields[1] == "prices");
            ++depth;
            continue;
        }
        if (fields[0] == "end") {
            depth = std::max(0, depth - 1);
            prices = prices && depth > 0;
            continue;
        }
        size_t part = 0;
        if (!prices || depth < 2 || fields.size() < 4 || !IsPartNumber(fields[3], part) ||
            fields[2] == "-") {
            continue;
        }
        ClothesUse& use = uses[fields[2]];
        if (kTexturePartModels[part]) {
            use.parts.insert(kTexturePartModels[part]);
        }
        AddTexture(use, fields[0]);
    }
}

// Rules between "rule" and "end" (CClothes::LoadClothesFile).
void ReadRules(const std::vector<std::string>& lines, std::map<std::string, ClothesUse>& uses) {
    bool rules = false;
    for (const std::string& line : lines) {
        const std::vector<std::string> fields = Fields(line);
        if (fields.empty()) {
            continue;
        }
        if (!rules) {
            rules = fields[0] == "rule";
            continue;
        }
        if (fields[0] == "end") {
            rules = false;
        } else if (fields[0] == "setc" && fields.size() >= 5 && fields[3] != "-") {
            uses[fields[3]].parts.insert(fields[2]);
            AddTexture(uses[fields[3]], fields[4]);
        } else if (fields[0] == "tex" && fields.size() >= 3) {
            AddTexture(uses[fields[1]], fields[2]);
        } else if (fields[0] == "cuts" && fields.size() >= 3) {
            uses[fields[1]].cutsceneModel = fields[2];
        }
    }
}

}

bool ClothesArchive::Open(const std::filesystem::path& gameDir, std::string& error) {
    if (!archive.Open(gameDir / std::filesystem::u8path(kPlayerArchive), error)) {
        return false;
    }
    const std::vector<ImgEntry>& list = archive.Entries();
    for (size_t i = 0; i < list.size(); ++i) {
        std::string stem;
        std::string extension;
        SplitFileName(list[i].name, stem, extension);
        if (!entries.emplace(ToLowerAscii(list[i].name), i).second) {
            continue;
        }
        if (extension == "dff") {
            models.push_back(stem);
        } else if (extension == "txd") {
            textures.push_back(stem);
        }
    }
    return true;
}

bool ClothesArchive::Read(const std::string& fileName, std::vector<uint8_t>& bytes,
                          std::string& error) {
    const auto found = entries.find(ToLowerAscii(fileName));
    if (found == entries.end()) {
        error = std::string(kPlayerArchive) + " has no entry " + fileName;
        return false;
    }
    return archive.ReadEntry(archive.Entries()[found->second], bytes, error);
}

bool ReadClothesUses(const std::filesystem::path& gameDir,
                     std::map<std::string, ClothesUse>& uses, std::string& error) {
    std::vector<std::string> shopping;
    std::vector<std::string> rules;
    if (!ReadFileLines(gameDir / std::filesystem::u8path(kShoppingFile), shopping, error) ||
        !ReadFileLines(gameDir / std::filesystem::u8path(kClothesFile), rules, error)) {
        return false;
    }
    ReadShopping(shopping, uses);
    ReadRules(rules, uses);
    for (const char* item : kDefaultItems) {
        uses[item].parts.insert(item);
    }
    return true;
}

}
