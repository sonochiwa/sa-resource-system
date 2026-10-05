#pragma once

#include "converter/convert/game_files.h"
#include "converter/convert/material_builder.h"
#include "converter/convert/texture_binder.h"
#include "converter/gltf/gltf_document.h"
#include "converter/librw_session.h"

#include <string>
#include <vector>

namespace convert {

// Turns the model's paintjob TXDs (<model>1.txd ...) into KHR_materials_variants:
// one variant per TXD in the game's order, mapping every remap material to a
// copy whose base colour texture is the first texture of that TXD, as the
// engine uses it (format.md 7.5).
bool BuildPaintjobs(GameFiles& files, LibrwSession& session, const std::string& model,
                    MaterialBuilder& materials, TextureBinder& textures,
                    gltf::Document& document, std::vector<std::string>& notes,
                    std::string& error);

}
