#pragma once

#include "converter/convert/object_archives.h"
#include "converter/convert/object_catalog.h"
#include "converter/formats/collision.h"

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace convert {

// The collision model every model info ends up with after the game's
// collision loading: COLFILE lines of default.dat through
// CFileLoader::LoadCollisionFile, then every COL file of the IMG archives
// through LoadCollisionFileFirstTime in slot order. Entries bind by model ID
// when the ID's model has the entry's name, else by name; models whose IDE
// line gave them a shared engine collision (weapons, hier clumps, peds) take
// no entry; a timed model hands its collision to its day/night partner.
class CollisionLibrary {
public:
    struct Binding {
        formats::ColModel model;
        // "gta3.img/lae.col entry 12", for notes.
        std::string source;
        // The entry names another model; the partner of a day/night pair
        // shares it.
        bool shared = false;
    };

    bool Load(const std::filesystem::path& gameDir, ArchiveSet& archives,
              const ModelCatalog& catalog, std::string& error);

    // The collision of a model ID, or nullptr.
    const Binding* For(int32_t id) const;
    size_t Entries() const { return entries; }
    size_t Unbound() const { return unbound; }

private:
    void Bind(const formats::ColModel& model, const std::string& source, bool byNameOnly,
              const ModelCatalog& catalog);

    std::map<int32_t, Binding> bindings;
    std::map<int32_t, bool> notOwner;
    size_t entries = 0;
    size_t unbound = 0;
};

}
