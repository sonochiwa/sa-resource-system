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
// images. A texture used by two or more models, or found in a dictionary
// other than the model's own (a parent, vehicle.txd), is shared: it is
// written once to textures/shared/<txd>/<name>.png and referenced by uri; the
// others are embedded in the model's glb (format.md 9.2).
class ObjectTextures {
public:
    struct Resolved {
        std::string txd;
        // The texture's name in its dictionary.
        std::string name;
        uint32_t models = 0;
        // A model found it in a dictionary other than its own.
        bool inherited = false;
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
    // Shared textures go to a file, whose path must be a logical path
    // (format.md 2.2); a texture or dictionary name that is none is embedded
    // in each glb that uses it.
    bool IsShared(const Resolved& texture) const;
    // Every shared texture of one dictionary.
    std::vector<std::string> SharedOf(const std::string& txd) const;
    const std::vector<std::string>* NamesOf(const std::string& txd) const;

    // The decoded texture of a dictionary of search, the dictionaries the
    // caller works through (a model's TXD and parents). Decoded dictionaries
    // stay while the searches name them: reading another drops every one
    // search does not name.
    const TextureImage* Image(ArchiveSet& archives, LibrwSession& session,
                              const std::vector<std::string>& search, const std::string& txd,
                              const std::string& name, std::string& error);

private:
    const TextureDictionary* Dictionary(ArchiveSet& archives, LibrwSession& session,
                                        const std::vector<std::string>& search,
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

}
