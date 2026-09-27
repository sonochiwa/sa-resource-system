#pragma once

#include "converter/validate/glb_check.h"
#include "vfs/file_index.h"

#include <string>

namespace validate {

// Checks one layer's copy of an asset directory: asset.json against the
// schema and the manifest rules the schema cannot state, the model glb, the
// loose PNG files and, for texture sets, the PNG folder.
void CheckAssetSource(const CheckContext& context, const vfs::AssetEntry& entry,
                      const vfs::AssetSource& source);

// Checks a glb that has no asset.json: everything but the type rules.
void CheckLooseGlb(const CheckContext& context, const std::wstring& physical,
                   const std::string& logicalPath);

// "line 3, column 14" for a byte offset named in a JSON parse error, or the
// error unchanged.
std::string DescribeJsonError(const std::string& text, const std::string& error);

}  // namespace validate
