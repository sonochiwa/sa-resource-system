#include "converter/convert/object_textures.h"

#include "converter/ascii_text.h"
#include "converter/convert/object_converter.h"
#include "converter/formats/breakable.h"
#include "converter/formats/dff_structure.h"
#include "converter/rw_ids.h"
#include "converter/rw_scan.h"
#include "vfs/logical_path.h"

#include <algorithm>
#include <set>

namespace convert {

namespace {

// RpSkin geometry plugin.
constexpr uint32_t kPluginSkin = 0x116;

std::string Key(const std::string& txd, const std::string& name) {
    return txd + "|" + ToLowerAscii(name);
}

void AddName(std::vector<std::string>& names, std::set<std::string>& seen,
             const std::string& name) {
    const std::string lower = ToLowerAscii(name);
    if (!lower.empty() && seen.insert(lower).second) {
        names.push_back(lower);
    }
}

}

bool ScanModelSource(const std::vector<uint8_t>& dff, std::vector<std::string>& names,
                     bool& skinned, std::string& error) {
    skinned = false;
    const ScanResult scan = ScanRwFile(dff);
    if (!scan.ok) {
        error = "chunk walk: " + scan.error;
        return false;
    }
    std::set<std::string> seen;
    for (const TextureReference& reference : scan.textureRefs) {
        AddName(names, seen, reference.name);
    }
    formats::DffFile file;
    const formats::ParseStatus status = formats::ReadDffFile({dff.data(), dff.size()}, file);
    if (!status.Ok()) {
        error = "DFF structure: " + status.message;
        return false;
    }
    for (const formats::DffClump& clump : file.clumps) {
        for (const formats::DffGeometry& geometry : clump.geometries) {
            for (const formats::PluginChunk& plugin : geometry.plugins) {
                skinned = skinned || plugin.id == kPluginSkin;
                formats::Breakable breakable;
                if (plugin.id != kPluginBreakableModel ||
                    !formats::ParseBreakable(plugin.data, breakable).Ok()) {
                    continue;
                }
                for (const formats::BreakableMaterial& material : breakable.materials) {
                    AddName(names, seen, material.texture);
                }
            }
        }
    }
    return true;
}

bool ObjectTextures::ScanDictionaries(ArchiveSet& archives, std::string& error) {
    for (const std::string& entry : archives.EntriesWithExtension("txd")) {
        std::vector<uint8_t> bytes;
        if (!archives.Read(entry, bytes, error)) {
            return false;
        }
        const ScanResult scan = ScanRwFile(bytes);
        std::vector<std::string>& names = dictionaries[entry.substr(0, entry.size() - 4)];
        for (const NativeTexture& texture : scan.nativeTextures) {
            names.push_back(texture.name);
        }
    }
    return true;
}

void ObjectTextures::CountModel(const ModelCatalog& catalog, const ModelDefinition& definition,
                                const std::vector<std::string>& references) {
    const std::vector<std::string> chain = catalog.TextureSearch(definition);
    const std::string own = ToLowerAscii(definition.txd);
    for (const std::string& reference : references) {
        for (const std::string& dictionary : chain) {
            const auto found = dictionaries.find(dictionary);
            if (found == dictionaries.end()) {
                continue;
            }
            const auto texture = std::find_if(
                found->second.begin(), found->second.end(),
                [&](const std::string& name) { return ToLowerAscii(name) == reference; });
            if (texture == found->second.end()) {
                continue;
            }
            Resolved& use = uses[Key(dictionary, *texture)];
            use.txd = dictionary;
            use.name = *texture;
            ++use.models;
            use.inherited = use.inherited || dictionary != own;
            break;
        }
    }
}

const ObjectTextures::Resolved* ObjectTextures::Resolve(const ModelCatalog& catalog,
                                                        const ModelDefinition& definition,
                                                        const std::string& name) const {
    for (const std::string& dictionary : catalog.TextureSearch(definition)) {
        const auto found = uses.find(Key(dictionary, name));
        if (found != uses.end()) {
            return &found->second;
        }
        const auto names = dictionaries.find(dictionary);
        if (names != dictionaries.end() &&
            std::any_of(names->second.begin(), names->second.end(), [&](const std::string& n) {
                return ToLowerAscii(n) == ToLowerAscii(name);
            })) {
            return nullptr;
        }
    }
    return nullptr;
}

void ObjectTextures::AddLooseDictionary(const std::string& txd, std::vector<uint8_t> bytes) {
    std::vector<std::string>& names = dictionaries[txd];
    for (const NativeTexture& texture : ScanRwFile(bytes).nativeTextures) {
        names.push_back(texture.name);
    }
    loose[txd] = std::move(bytes);
}

bool ObjectTextures::IsShared(const Resolved& texture) const {
    return (texture.models >= 2 || texture.inherited || loose.count(texture.txd) != 0) &&
           vfs::IsValidLogicalPath(std::string(kSharedTexturesDir) + "/" + texture.txd + "/" +
                                   texture.name + ".png");
}

std::vector<std::string> ObjectTextures::SharedOf(const std::string& txd) const {
    std::vector<std::string> names;
    for (const auto& [key, use] : uses) {
        if (use.txd == txd && IsShared(use)) {
            names.push_back(use.name);
        }
    }
    return names;
}

const std::vector<std::string>* ObjectTextures::NamesOf(const std::string& txd) const {
    const auto found = dictionaries.find(txd);
    return found != dictionaries.end() ? &found->second : nullptr;
}

const TextureDictionary* ObjectTextures::Dictionary(ArchiveSet& archives, LibrwSession& session,
                                                    const std::vector<std::string>& search,
                                                    const std::string& txd, std::string& error) {
    for (const TextureDictionary& cached : cache) {
        if (cached.name == txd) {
            return &cached;
        }
    }
    cache.remove_if([&search](const TextureDictionary& cached) {
        return std::find(search.begin(), search.end(), cached.name) == search.end();
    });
    std::vector<uint8_t> bytes;
    TextureDictionary dictionary;
    const auto path = loose.find(txd);
    if (path != loose.end()) {
        bytes = path->second;
    } else if (!archives.Read(txd + ".txd", bytes, error)) {
        return nullptr;
    }
    if (!LoadTextureDictionary(session, bytes, txd, dictionary, error)) {
        return nullptr;
    }
    cache.push_front(std::move(dictionary));
    return &cache.front();
}

const TextureImage* ObjectTextures::Image(ArchiveSet& archives, LibrwSession& session,
                                          const std::vector<std::string>& search,
                                          const std::string& txd, const std::string& name,
                                          std::string& error) {
    const TextureDictionary* dictionary = Dictionary(archives, session, search, txd, error);
    if (dictionary == nullptr) {
        return nullptr;
    }
    const TextureImage* image = dictionary->Find(name);
    if (image == nullptr) {
        error = txd + ".txd has no texture " + name;
    }
    return image;
}

}
