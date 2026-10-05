#include "converter/convert/object_catalog.h"

#include "converter/ascii_text.h"
#include "converter/convert/carmods_file.h"
#include "converter/file_io.h"

#include <algorithm>
#include <cstdlib>
#include <iterator>
#include <string_view>

namespace convert {

namespace {

// The game reads default.dat first, then gta.dat; IDE lines load in that order.
constexpr const char* kDatFiles[] = {"data/default.dat", "data/gta.dat"};
// CFileLoader::LoadObject and LoadTimeObject read the legacy multi-mesh form
// when the first draw distance is below this.
constexpr float kLegacyDrawDistance = 4.0f;
// Reading a cars line parents the vehicle TXD to the shared vehicle.txd.
constexpr const char* kVehicleTxd = "vehicle";
constexpr const char* kCarModsDat = "data/carmods.dat";
// LoadVehicleUpgrades sets up these two after the parts of every mods line.
constexpr const char* kUniversalParts[] = {"hydralics", "stereo"};
// The name prefixes CAtomicModelInfo::SetupVehicleUpgradeFlags knows; a
// match marks the model to use the common vehicle dictionary.
constexpr std::string_view kUpgradePrefixes[] = {
    "bnt_", "bntl_", "bntr_", "spl_",  "wg_l_", "wg_r",     "fbb_",   "bbb_",   "lgt_",
    "rf_",  "nto_",  "hydralics", "stereo", "chss_", "wheel_", "exh_", "fbmp_", "rbmp_",
    "misc_a_", "misc_b_", "misc_c_"};

bool HasUpgradePrefix(const std::string& lowerName) {
    for (const std::string_view prefix : kUpgradePrefixes) {
        if (lowerName.compare(0, prefix.size(), prefix) == 0) {
            return true;
        }
    }
    return false;
}

std::string NormalizeRelative(std::string_view path) {
    std::string result = ToLowerAscii(path);
    std::replace(result.begin(), result.end(), '\\', '/');
    return result;
}

std::string FileStem(const std::string& path) {
    const size_t slash = path.find_last_of('/');
    std::string stem;
    std::string extension;
    SplitFileName(slash == std::string::npos ? path : path.substr(slash + 1), stem, extension);
    return stem;
}

int32_t ToInt(const std::string& text) {
    return static_cast<int32_t>(std::strtol(text.c_str(), nullptr, 10));
}

float ToFloat(const std::string& text) {
    return static_cast<float>(std::strtod(text.c_str(), nullptr));
}

uint32_t ToFlags(const std::string& text) {
    return static_cast<uint32_t>(std::strtoul(text.c_str(), nullptr, 10));
}

// objs and tobj share the legacy form: a mesh count, that many draw
// distances, then flags (and for tobj the two hours).
bool ReadDistanceAndFlags(const std::vector<std::string>& fields, size_t trailing,
                          ModelDefinition& definition) {
    if (fields.size() == 5 + trailing && ToFloat(fields[3]) >= kLegacyDrawDistance) {
        definition.drawDistance = ToFloat(fields[3]);
        definition.flags = ToFlags(fields[4]);
        return true;
    }
    if (fields.size() < 4) {
        return false;
    }
    const int32_t meshes = ToInt(fields[3]);
    if (meshes < 1 || meshes > 3 || fields.size() < 5 + static_cast<size_t>(meshes) + trailing) {
        return false;
    }
    definition.legacyForm = true;
    definition.drawDistance = ToFloat(fields[4]);
    definition.flags = ToFlags(fields[4 + static_cast<size_t>(meshes)]);
    return true;
}

bool ReadTimes(const std::vector<std::string>& fields, ModelDefinition& definition) {
    if (fields.size() < 2) {
        return false;
    }
    definition.timeOn = ToInt(fields[fields.size() - 2]);
    definition.timeOff = ToInt(fields[fields.size() - 1]);
    return true;
}

bool ParseModelLine(const std::string& section, const std::vector<std::string>& fields,
                    ModelDefinition& definition) {
    if (fields.size() < 3) {
        return false;
    }
    definition.id = ToInt(fields[0]);
    definition.name = fields[1];
    definition.lower = ToLowerAscii(fields[1]);
    definition.txd = ToLowerAscii(fields[2]);
    if (section == "objs") {
        definition.kind = ObjectKind::Object;
        return ReadDistanceAndFlags(fields, 0, definition);
    }
    if (section == "tobj") {
        definition.kind = ObjectKind::TimedObject;
        return ReadDistanceAndFlags(fields, 2, definition) && ReadTimes(fields, definition);
    }
    if (section == "anim") {
        definition.kind = ObjectKind::AnimatedObject;
        if (fields.size() < 6) {
            return false;
        }
        definition.animFile = fields[3];
        definition.drawDistance = ToFloat(fields[4]);
        definition.flags = ToFlags(fields[5]);
        return true;
    }
    if (section == "weap") {
        definition.kind = ObjectKind::Weapon;
        if (fields.size() < 6) {
            return false;
        }
        definition.animFile = fields[3];
        definition.drawDistance = ToFloat(fields[5]);
        return true;
    }
    if (section == "hier") {
        definition.kind = ObjectKind::Clump;
        return true;
    }
    if (section == "cars") {
        definition.kind = ObjectKind::Vehicle;
        return true;
    }
    if (section == "peds") {
        definition.kind = ObjectKind::Ped;
        return true;
    }
    return false;
}

// CTimeInfo::FindOtherTimeModel (0x4C47E0): the first "_nt" becomes "_dy"
// (strstr at 0x4C4805), else the first "_dy" becomes "_nt" (0x4C4824);
// strncpy_s ends the name after the suffix.
bool OtherTimeName(const std::string& name, std::string& other) {
    size_t at = name.find("_nt");
    const char* replacement = "_dy";
    if (at == std::string::npos) {
        at = name.find("_dy");
        replacement = "_nt";
    }
    if (at == std::string::npos) {
        return false;
    }
    other = name.substr(0, at) + replacement;
    return true;
}

}

const char* ObjectKindName(ObjectKind kind) {
    switch (kind) {
    case ObjectKind::Object:
        return "object";
    case ObjectKind::TimedObject:
        return "timedObject";
    case ObjectKind::AnimatedObject:
        return "animatedObject";
    case ObjectKind::Clump:
        return "clump";
    case ObjectKind::Weapon:
        return "weapon";
    case ObjectKind::Vehicle:
        return "vehicle";
    case ObjectKind::Ped:
        return "ped";
    }
    return "?";
}

bool ModelCatalog::Load(const std::filesystem::path& gameDir, std::string& error) {
    for (const char* datFile : kDatFiles) {
        std::vector<std::string> lines;
        if (!ReadFileLines(gameDir / std::filesystem::u8path(datFile), lines, error)) {
            return false;
        }
        for (const std::string& line : lines) {
            const std::vector<std::string> fields = SplitFields(line);
            if (fields.size() >= 2 && ToLowerAscii(fields[0]) == "ide") {
                const std::string file = NormalizeRelative(fields[1]);
                if (std::find(ideFiles.begin(), ideFiles.end(), file) == ideFiles.end()) {
                    ideFiles.push_back(file);
                }
            }
        }
    }
    for (const std::string& file : ideFiles) {
        std::vector<std::string> lines;
        if (!ReadFileLines(gameDir / std::filesystem::u8path(file), lines, error)) {
            return false;
        }
        ParseFile(file, lines);
    }
    std::vector<std::string> carMods;
    if (!ReadFileLines(gameDir / std::filesystem::u8path(kCarModsDat), carMods, error)) {
        return false;
    }
    MarkVehicleUpgrades(carMods);
    return true;
}

// CVehicleModelInfo::LoadVehicleUpgrades (0x5B65A0) holds every call of
// SetupVehicleUpgradeFlags (0x4C4570): on both models of a link line, on
// the parts of a mods line and then hydralics and stereo, and on the wheels
// of a wheel line, each found as CModelInfo::GetModelInfo(name) finds it.
void ModelCatalog::MarkVehicleUpgrades(const std::vector<std::string>& carMods) {
    std::vector<std::string> names;
    for (const CarModsLine& line : ReadCarModsLines(carMods)) {
        const std::vector<std::string>& fields = line.fields;
        if (line.section == CarModsSection::kLink) {
            names.insert(names.end(), fields.begin(), fields.begin() + std::min<size_t>(
                                                                         2, fields.size()));
        } else {
            names.insert(names.end(), fields.begin() + 1, fields.end());
        }
        if (line.section == CarModsSection::kMods) {
            names.insert(names.end(), std::begin(kUniversalParts), std::end(kUniversalParts));
        }
    }
    for (const std::string& name : names) {
        const ModelDefinition* model = ByName(name);
        if (model != nullptr && HasUpgradePrefix(model->lower)) {
            definitions[byId.at(model->id)].vehicleUpgrade = true;
        }
    }
}

void ModelCatalog::ParseFile(const std::string& file, const std::vector<std::string>& lines) {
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
        if (section == "txdp") {
            txdParents[ToLowerAscii(fields[0])] = ToLowerAscii(fields[1]);
            continue;
        }
        if (section == "2dfx") {
            ++ide2dEffects[ToInt(fields[0])];
            continue;
        }
        ModelDefinition definition;
        if (!ParseModelLine(section, fields, definition)) {
            continue;
        }
        definition.ideFile = file;
        definition.area = FileStem(file);
        if (definition.kind == ObjectKind::Vehicle) {
            txdParents[definition.txd] = kVehicleTxd;
        }
        AddDefinition(std::move(definition));
    }
}

void ModelCatalog::AddDefinition(ModelDefinition definition) {
    definition.loadOrder = definitions.size();
    const auto previous = byId.find(definition.id);
    if (previous != byId.end()) {
        std::vector<int32_t>& ids = idsByName[definitions[previous->second].lower];
        ids.erase(std::remove(ids.begin(), ids.end(), definition.id), ids.end());
    }
    if (definition.kind == ObjectKind::TimedObject) {
        std::string otherName;
        const ModelDefinition* other =
            OtherTimeName(definition.name, otherName) ? ByName(otherName) : nullptr;
        if (other != nullptr && other->kind == ObjectKind::TimedObject) {
            definition.otherTimeModel = other->id;
            definitions[byId.at(other->id)].otherTimeModel = definition.id;
        }
    }
    byId[definition.id] = definitions.size();
    std::vector<int32_t>& ids = idsByName[definition.lower];
    ids.insert(std::upper_bound(ids.begin(), ids.end(), definition.id), definition.id);
    definitions.push_back(std::move(definition));
}

const ModelDefinition* ModelCatalog::ById(int32_t id) const {
    const auto found = byId.find(id);
    return found != byId.end() ? &definitions[found->second] : nullptr;
}

const ModelDefinition* ModelCatalog::ByName(const std::string& name) const {
    const auto found = idsByName.find(ToLowerAscii(name));
    if (found == idsByName.end() || found->second.empty()) {
        return nullptr;
    }
    return ById(found->second.front());
}

std::vector<std::string> ModelCatalog::TextureSearch(const ModelDefinition& definition) const {
    std::vector<std::string> chain = TxdChain(definition.txd);
    if (!definition.vehicleUpgrade) {
        return chain;
    }
    chain.erase(std::remove(chain.begin(), chain.end(), kVehicleTxd), chain.end());
    chain.insert(chain.begin(), kVehicleTxd);
    return chain;
}

std::vector<std::string> ModelCatalog::TxdChain(const std::string& txd) const {
    std::vector<std::string> chain;
    std::string current = ToLowerAscii(txd);
    while (!current.empty() &&
           std::find(chain.begin(), chain.end(), current) == chain.end()) {
        chain.push_back(current);
        const auto parent = txdParents.find(current);
        current = parent != txdParents.end() ? parent->second : std::string();
    }
    return chain;
}

}
