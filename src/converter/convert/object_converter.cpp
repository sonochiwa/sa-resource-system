#include "converter/convert/object_converter.h"

#include "converter/ascii_text.h"
#include "converter/convert/cutscene_scene.h"
#include "converter/convert/dff_model.h"
#include "converter/convert/loose_textures.h"
#include "converter/convert/material_builder.h"
#include "converter/convert/object_manifest.h"
#include "converter/convert/object_scene.h"
#include "converter/convert/texture_binder.h"
#include "converter/convert/texture_cache_seed.h"
#include "converter/convert/vehicle_converter.h"
#include "converter/file_io.h"
#include "converter/gltf/glb_writer.h"

#include <algorithm>
#include <system_error>

namespace convert {

namespace {

constexpr const char* kGenerator = "ResourceConverter";
constexpr const char* kIconSuffix = "icon";
constexpr const char* kCrosshairSuffix = "crosshair";
// The parent dictionary of every vehicle dictionary, which the game loads by
// path; vehicle upgrades use its textures.
constexpr const char* kVehicleTxd = "vehicle";
constexpr const char* kVehicleTxdFile = "models/generic/vehicle.txd";

bool InScope(ObjectKind kind) {
    return kind == ObjectKind::Object || kind == ObjectKind::TimedObject ||
           kind == ObjectKind::AnimatedObject || kind == ObjectKind::Clump ||
           kind == ObjectKind::Weapon;
}

bool IsAtomicKind(ObjectKind kind) {
    return kind == ObjectKind::Object || kind == ObjectKind::TimedObject;
}

bool MakeDirectories(const std::filesystem::path& directory, std::string& error) {
    std::error_code code;
    std::filesystem::create_directories(directory, code);
    if (code) {
        error = "cannot create " + PathToUtf8(directory) + ": " + code.message();
        return false;
    }
    return true;
}

// From content/base/<asset path>/<model>.glb up to content/base.
std::string UpToBase(const ModelDefinition& definition) {
    return definition.kind == ObjectKind::Weapon ? "../../" : "../../../";
}

class ModelTextures {
public:
    ModelTextures(ObjectContext& target, const ModelDefinition& object)
        : context(target), definition(object) {}

    bool Collect(TextureBinder& binder, ObjectConversion& result, std::string& error) {
        const auto references = context.references.find(definition.id);
        if (references == context.references.end()) {
            return true;
        }
        for (const std::string& name : references->second) {
            const ObjectTextures::Resolved* resolved =
                context.textures.Resolve(context.catalog, definition, name);
            if (resolved == nullptr) {
                continue;
            }
            const TextureImage* image = context.textures.Image(
                context.archives, context.session, resolved->txd, resolved->name, error);
            if (image == nullptr) {
                return false;
            }
            if (context.textures.IsShared(*resolved)) {
                TextureImage reference = *image;
                reference.rgba.clear();
                shared.textures.push_back(std::move(reference));
                binder.SetSharedUri(resolved->name, UpToBase(definition) + kSharedTexturesDir +
                                                        "/" + resolved->txd + "/" +
                                                        resolved->name + ".png");
                ++result.sharedTextures;
            } else {
                own.textures.push_back(*image);
                ++result.embeddedTextures;
            }
        }
        return true;
    }

    TextureDictionary shared;
    TextureDictionary own;

private:
    ObjectContext& context;
    const ModelDefinition& definition;
};

}

const formats::ColModel* ObjectCollision(const ObjectContext& context,
                                         const ModelDefinition& definition,
                                         const SourceModel& source,
                                         std::vector<std::string>& notes) {
    const bool ownsCollision = definition.kind != ObjectKind::Weapon &&
                               definition.kind != ObjectKind::Clump;
    const CollisionLibrary::Binding* binding = context.collisions.For(definition.id);
    if (!ownsCollision) {
        notes.push_back("collision: the engine's shared weapon or bounding-box model "
                        "(IDE loader); none written");
        if (source.hasCollision) {
            notes.push_back("collision: DFF collision chunk dropped; the engine ignores it");
        }
        return nullptr;
    }
    if (binding != nullptr) {
        if (binding->shared) {
            notes.push_back("collision: " + binding->source +
                            ", shared with the day/night partner as the engine does");
        }
        if (source.hasCollision) {
            notes.push_back("collision: DFF collision chunk dropped; the engine reads it only "
                            "for vehicles");
        }
        return &binding->model;
    }
    if (source.hasCollision) {
        notes.push_back("collision: from the DFF collision chunk; no COL entry names the model");
        return &source.collision;
    }
    notes.push_back("collision: no COL entry names the model; none written");
    return nullptr;
}

bool ReferencedTextures(ObjectContext& context, const ModelDefinition& definition,
                        TextureDictionary& textures, TextureDictionary& vehicleTextures,
                        std::string& error) {
    const auto references = context.references.find(definition.id);
    if (references == context.references.end()) {
        return true;
    }
    for (const std::string& name : references->second) {
        const ObjectTextures::Resolved* resolved =
            context.textures.Resolve(context.catalog, definition, name);
        if (resolved == nullptr) {
            continue;
        }
        const TextureImage* image = context.textures.Image(context.archives, context.session,
                                                           resolved->txd, resolved->name, error);
        if (image == nullptr) {
            return false;
        }
        (resolved->txd == kVehicleTxd ? vehicleTextures : textures).textures.push_back(*image);
    }
    return true;
}

namespace {

// Weapon TXD textures the HUD looks up by name (<model>icon, <model>crosshair),
// written as loose PNGs beside the glb.
bool HudTextures(ObjectContext& context, const ModelDefinition& definition,
                 std::vector<const TextureImage*>& textures, std::string& error) {
    const std::vector<std::string>* names = context.textures.NamesOf(definition.txd);
    if (definition.kind != ObjectKind::Weapon || names == nullptr) {
        return true;
    }
    for (const std::string& name : *names) {
        const std::string lower = ToLowerAscii(name);
        if (lower != definition.lower + kIconSuffix &&
            lower != definition.lower + kCrosshairSuffix) {
            continue;
        }
        const TextureImage* image = context.textures.Image(context.archives, context.session,
                                                           definition.txd, name, error);
        if (image == nullptr) {
            return false;
        }
        textures.push_back(image);
    }
    return true;
}

void NoteSource(const SourceModel& source, std::vector<std::string>& notes) {
    notes.insert(notes.end(), source.unsupported.begin(), source.unsupported.end());
    if (source.lights > 0) {
        notes.push_back(std::to_string(source.lights) +
                        " clump lights dropped; the game never reads them");
    }
}

}

bool IsConverted(const ObjectContext& context, const ModelDefinition* definition) {
    return definition != nullptr &&
           std::find(context.models.begin(), context.models.end(), definition) !=
               context.models.end();
}

std::filesystem::path ObjectAssetDirectory(const std::filesystem::path& outDir,
                                           const ModelDefinition& definition) {
    return outDir / std::filesystem::u8path(kBaseContentDir) /
           std::filesystem::u8path(ObjectAssetPath(definition));
}

bool OpenObjectContext(const std::filesystem::path& gameDir, const std::filesystem::path& outDir,
                       ObjectContext& context, std::string& error) {
    context.gameDir = gameDir;
    context.outDir = outDir;
    std::vector<uint8_t> vehicleTxd;
    if (!context.catalog.Load(gameDir, error) || !context.archives.Open(gameDir, error) ||
        !context.collisions.Load(gameDir, context.archives, context.catalog, error) ||
        !context.lods.Load(gameDir, context.archives, error) ||
        !context.textures.ScanDictionaries(context.archives, error) ||
        !context.upgrades.Load(gameDir, error) ||
        !ReadFileBytes(gameDir / std::filesystem::u8path(kVehicleTxdFile), vehicleTxd, error) ||
        !context.session.Start(error)) {
        return false;
    }
    context.textures.AddLooseDictionary(kVehicleTxd, std::move(vehicleTxd));
    for (const ModelDefinition& definition : context.catalog.Definitions()) {
        if (!InScope(definition.kind) || context.catalog.ById(definition.id) != &definition) {
            continue;
        }
        if (!context.archives.Has(definition.lower + ".dff")) {
            context.withoutDff.push_back(&definition);
            continue;
        }
        std::vector<uint8_t> bytes;
        std::vector<std::string> references;
        bool skinned = false;
        if (!context.archives.Read(definition.lower + ".dff", bytes, error) ||
            !ScanModelSource(bytes, references, skinned, error)) {
            error = definition.name + ": " + error;
            return false;
        }
        if (skinned) {
            context.skinned.push_back(&definition);
        }
        context.references[definition.id] = references;
        context.textures.CountModel(context.catalog, definition, references);
        context.models.push_back(&definition);
    }
    return true;
}

bool ConvertObject(ObjectContext& context, const ModelDefinition& definition,
                   ObjectConversion& result, std::string& error) {
    std::vector<uint8_t> dff;
    SourceModel source;
    if (!context.archives.Read(definition.lower + ".dff", dff, error) ||
        !LoadSourceModel(context.session, dff, source, error)) {
        return false;
    }
    NoteSource(source, result.notes);
    gltf::Document document;
    document.generator = kGenerator;
    ModelTextures textures(context, definition);
    const std::filesystem::path cache = context.outDir / kTextureCacheDir;
    TextureBinder binder(document, textures.shared, textures.own, std::string(), cache);
    if (!textures.Collect(binder, result, error)) {
        return false;
    }
    MaterialBuilder materials(document, binder, result.notes);
    materials.DisableVehicleConventions();
    materials.SetUvAnimations(&source.uvAnimationDictionary);
    const formats::ColModel* collision = ObjectCollision(context, definition, source, result.notes);
    // A skinned clump keeps its frames, HAnim hierarchy and skin as a clump
    // loaded by name does (format.md 6.5); its collision stays the engine's.
    const bool skinned = std::find(context.skinned.begin(), context.skinned.end(), &definition) !=
                         context.skinned.end();
    const bool built =
        IsAtomicKind(definition.kind)
            ? BuildAtomicObjectScene(source, definition, collision, materials, binder, document,
                                     result.notes, error)
        : skinned ? BuildClumpScene(source, definition.name, materials, document, result.notes,
                                    error) &&
                        AddObjectCollision(document, collision, result.notes, error)
                  : BuildClumpObjectScene(source, definition, collision, materials, document,
                                          result.notes, error);
    if (!built) {
        return false;
    }
    uint32_t flags = definition.flags;
    if (IsAtomicKind(definition.kind) && (flags & kIdeFlagDamageable) != 0 &&
        SelectAtomics(source).damaged < 0) {
        flags &= ~kIdeFlagDamageable;
        result.notes.push_back("damageable flag dropped: the glb has no damaged mesh "
                               "(format.md 12.1)");
    }
    const ModelDefinition* partner = definition.otherTimeModel >= 0
                                         ? context.catalog.ById(definition.otherTimeModel)
                                         : nullptr;
    const int32_t lodId = definition.kind != ObjectKind::Weapon &&
                                  definition.kind != ObjectKind::Clump
                              ? context.lods.UniqueLod(definition.id)
                              : -1;
    const ModelDefinition* lod = lodId >= 0 ? context.catalog.ById(lodId) : nullptr;
    if ((partner != nullptr && !IsConverted(context, partner)) ||
        (lod != nullptr && !IsConverted(context, lod))) {
        result.notes.push_back("timePair or lod model is not converted; not written");
    }
    std::vector<const TextureImage*> hud;
    if (!HudTextures(context, definition, hud, error)) {
        return false;
    }
    result.looseTextures = hud.size();
    const UpgradeInfo upgrade = context.upgrades.Info(definition.lower);
    const std::string manifest = BuildObjectManifest(
        definition, flags,
        IsConverted(context, partner) ? ObjectAssetPath(*partner) : std::string(),
        IsConverted(context, lod) ? ObjectAssetPath(*lod) : std::string(), hud,
        IsUpgradePart(definition) ? &upgrade : nullptr, result.notes);
    const std::filesystem::path directory = ObjectAssetDirectory(context.outDir, definition);
    result.glb = directory / std::filesystem::u8path(AssetSegment(definition.name) + ".glb");
    return MakeDirectories(directory, error) && gltf::WriteGlb(document, result.glb, error) &&
           WriteFileText(directory / "asset.json", manifest, error) &&
           WriteLooseTextures(hud, directory, cache, error);
}

bool WriteSharedTextures(ObjectContext& context, const std::string& txd, size_t& written,
                         std::string& error) {
    const std::vector<std::string> names = context.textures.SharedOf(txd);
    if (names.empty()) {
        return true;
    }
    const std::filesystem::path directory =
        context.outDir / std::filesystem::u8path(kBaseContentDir) /
        std::filesystem::u8path(kSharedTexturesDir) / std::filesystem::u8path(txd);
    if (!MakeDirectories(directory, error)) {
        return false;
    }
    for (const std::string& name : names) {
        const TextureImage* image =
            context.textures.Image(context.archives, context.session, txd, name, error);
        std::vector<uint8_t> png;
        if (image == nullptr || !EncodePng(*image, png, error) ||
            !WriteFileBytes(directory / std::filesystem::u8path(name + ".png"), png.data(),
                            png.size(), error) ||
            !SeedTextureCache(*image, png, context.outDir / kTextureCacheDir, error)) {
            return false;
        }
        ++written;
    }
    return true;
}

}
