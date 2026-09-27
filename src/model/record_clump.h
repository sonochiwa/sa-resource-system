#pragma once

#include "game/rw_types.h"
#include "model/clump_record.h"

#include <string>

namespace model {

// Creates the geometries, their plugin data and the clump of a record with
// the same calls a direct build makes (CreateGeometry, CreateMaterial and
// CreateClump), so the PBR side tables are filled the same way. Texture
// names resolve through RwTextureRead, so the caller sets up the
// dictionaries.
game::RpClump* CreateClumpFromRecord(const ClumpRecord& record, std::string& error);

}  // namespace model
