#pragma once

#include "converter/convert/asset_options.h"
#include "converter/convert/clothes_catalog.h"
#include "converter/librw_session.h"

#include <filesystem>
#include <string>

namespace verify {

// Compares a converted clothes item with its player.img DFF, per body shape:
// vertices, normals, texture coordinates, skin indices and weights in
// vanilla order, normal's triangles and materials, the hierarchy and inverse
// bind matrices, and the asset.json. glbOverride checks another glb (a
// Blender export) instead of the converted one.
bool VerifyClothesItem(convert::ClothesArchive& archive, LibrwSession& session,
                       const std::string& item, const convert::ClothesUse& use,
                       const std::filesystem::path& outDir,
                       const std::filesystem::path& glbOverride);

// Compares a converted clothes texture folder with its TXD, texture by
// texture as the loader builds them: size, raster format, pixels and the
// unused alpha byte.
bool VerifyClothesTexture(convert::ClothesArchive& archive, LibrwSession& session,
                          const std::string& name, const std::filesystem::path& outDir);

int VerifyClothesAssets(const convert::AssetOptions& options);

}
