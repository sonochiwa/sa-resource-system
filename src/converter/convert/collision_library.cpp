#include "converter/convert/collision_library.h"

#include "converter/ascii_text.h"
#include "converter/file_io.h"

#include <algorithm>

namespace convert {

namespace {

constexpr const char* kDatFiles[] = {"data/default.dat", "data/gta.dat"};

// IDE loaders that give the model a collision it does not own
// (SetColModel(..., false)): LoadWeaponObject, LoadClumpObject, LoadPedObject.
bool TakesEngineCollision(ObjectKind kind) {
    return kind == ObjectKind::Weapon || kind == ObjectKind::Clump || kind == ObjectKind::Ped;
}

std::vector<std::string> ColFileLines(const std::filesystem::path& gameDir, std::string& error) {
    std::vector<std::string> files;
    for (const char* datFile : kDatFiles) {
        std::vector<std::string> lines;
        if (!ReadFileLines(gameDir / std::filesystem::u8path(datFile), lines, error)) {
            return {};
        }
        for (const std::string& line : lines) {
            const std::vector<std::string> fields = SplitFields(line);
            if (fields.size() >= 3 && ToLowerAscii(fields[0]) == "colfile") {
                std::string path = ToLowerAscii(fields[2]);
                std::replace(path.begin(), path.end(), '\\', '/');
                files.push_back(path);
            }
        }
    }
    return files;
}

}

bool CollisionLibrary::Load(const std::filesystem::path& gameDir, ArchiveSet& archives,
                            const ModelCatalog& catalog, std::string& error) {
    for (const ModelDefinition& definition : catalog.Definitions()) {
        if (catalog.ById(definition.id) == &definition && TakesEngineCollision(definition.kind)) {
            notOwner[definition.id] = true;
        }
    }
    for (const std::string& file : ColFileLines(gameDir, error)) {
        std::vector<uint8_t> bytes;
        std::vector<formats::ColModel> models;
        if (!ReadFileBytes(gameDir / std::filesystem::u8path(file), bytes, error)) {
            return false;
        }
        const formats::ParseStatus status = formats::ParseColFile({bytes.data(), bytes.size()},
                                                                  models);
        if (!status.Ok()) {
            error = file + ": " + status.message;
            return false;
        }
        for (size_t i = 0; i < models.size(); ++i) {
            Bind(models[i], file + " entry " + std::to_string(i), true, catalog);
        }
    }
    if (!error.empty()) {
        return false;
    }
    for (const std::string& name : archives.EntriesWithExtension("col")) {
        std::vector<uint8_t> bytes;
        std::vector<formats::ColModel> models;
        if (!archives.Read(name, bytes, error)) {
            return false;
        }
        const formats::ParseStatus status = formats::ParseColFile({bytes.data(), bytes.size()},
                                                                  models);
        if (!status.Ok()) {
            error = name + ": " + status.message;
            return false;
        }
        const std::string where = archives.ArchiveOf(name) + "/" + name;
        for (size_t i = 0; i < models.size(); ++i) {
            Bind(models[i], where + " entry " + std::to_string(i), false, catalog);
        }
    }
    return true;
}

void CollisionLibrary::Bind(const formats::ColModel& model, const std::string& source,
                            bool byNameOnly, const ModelCatalog& catalog) {
    ++entries;
    const ModelDefinition* definition = byNameOnly ? nullptr : catalog.ById(model.modelId);
    if (definition == nullptr || definition->lower != ToLowerAscii(model.name)) {
        definition = catalog.ByName(model.name);
    }
    if (definition == nullptr) {
        ++unbound;
        return;
    }
    if (notOwner[definition->id]) {
        return;
    }
    Binding& binding = bindings[definition->id];
    binding = Binding{model, source, false};
    if (definition->otherTimeModel >= 0 && !byNameOnly) {
        bindings[definition->otherTimeModel] = Binding{model, source, true};
        notOwner[definition->otherTimeModel] = true;
    }
}

const CollisionLibrary::Binding* CollisionLibrary::For(int32_t id) const {
    const auto found = bindings.find(id);
    return found != bindings.end() ? &found->second : nullptr;
}

}
