#pragma once

#include "converter/convert/object_archives.h"
#include "converter/convert/object_catalog.h"
#include "converter/convert/texture_library.h"
#include "converter/librw_session.h"

#include <cstdint>
#include <list>
#include <map>
#include <string>
#include <vector>

namespace convert {

// The textures of the converted objects: which dictionary each material
// texture name resolves to (the model's TXD, then its txdp parents, as
// RwTextureRead searches), how many models use each texture, and the decoded
// images. A texture used by two or more models is shared: it is written once
// to textures/shared/<txd>/<name>.png and referenced by uri; the others are
// embedded in the model's glb (format.md 13.1).
class ObjectTextures {
public:
    struct Resolved {
        std::string txd;
        // The texture's name in its dictionary.
        std::string name;
        uint32_t models = 0;
    };

    // Reads the texture names of every TXD in the archives.
    bool ScanDictionaries(ArchiveSet& archives, std::string& error);
    // Adds a dictionary the game loads by path (vehicle.txd, which the
    // vehicle upgrades' dictionaries have as their parent). Its textures are
    // always shared: its folder holds every one of them.
    void AddLooseDictionary(const std::string& txd, std::vector<uint8_t> bytes);
    // Counts one model's references (lower-case names, each once).
    void CountModel(const ModelCatalog& catalog, const ModelDefinition& definition,
                    const std::vector<std::string>& references);

    // The texture a name resolves to for a model, or nullptr.
    const Resolved* Resolve(const ModelCatalog& catalog, const ModelDefinition& definition,
                            const std::string& name) const;
    // Shared textures go to a file; names IsLogicalName refuses are always
    // embedded.
    bool IsShared(const Resolved& texture) const;
    // Every shared texture of one dictionary.
    std::vector<std::string> SharedOf(const std::string& txd) const;
    const std::vector<std::string>* NamesOf(const std::string& txd) const;

    // The decoded texture; dictionaries stay cached while they are used.
    const TextureImage* Image(ArchiveSet& archives, LibrwSession& session, const std::string& txd,
                              const std::string& name, std::string& error);

private:
    const TextureDictionary* Dictionary(ArchiveSet& archives, LibrwSession& session,
                                        const std::string& txd, std::string& error);

    // Lower-case TXD name -> texture names as stored.
    std::map<std::string, std::vector<std::string>> dictionaries;
    // The file bytes of the dictionaries added by path.
    std::map<std::string, std::vector<uint8_t>> loose;
    // "txd|lower name" -> resolution with its use count.
    std::map<std::string, Resolved> uses;
    std::list<TextureDictionary> cache;
};

// Lower-case texture names a DFF's materials, MatFX slots, specular
// materials and breakable fragments reference, each once, in first-use order,
// and whether a geometry carries the Skin plugin.
bool ScanModelSource(const std::vector<uint8_t>& dff, std::vector<std::string>& names,
                     bool& skinned, std::string& error);

// True when every character is A-Z a-z 0-9 _ - or ., which a texture file
// name and its uri hold as they are (format.md 2.2, 13.1).
bool IsLogicalName(const std::string& name);

}
