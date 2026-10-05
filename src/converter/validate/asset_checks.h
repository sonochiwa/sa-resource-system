#pragma once

#include "converter/validate/glb_check.h"
#include "vfs/file_index.h"

#include <string>

namespace validate {

// Checks one layer's copy of an asset: a glb, its root data against the
// schema of its type included (format.md 3, 4), or a texture folder's
// asset.json and PNG files (format.md 13.4).
void CheckAssetSource(const CheckContext& context, const vfs::AssetEntry& entry,
                      const vfs::AssetSource& source);

// Checks a glb outside the category folders: everything but its type's rules
// and data.
void CheckLooseGlb(const CheckContext& context, const std::wstring& physical,
                   const std::string& logicalPath);

// "line 3, column 14" for a byte offset named in a JSON parse error, or the
// error unchanged.
std::string DescribeJsonError(const std::string& text, const std::string& error);

}  // namespace validate
