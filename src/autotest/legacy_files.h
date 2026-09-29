#pragma once

#include <string>
#include <string_view>

// The game's own model, texture, animation, collision and map files that
// the content replaces: the IMG archives, ped.ifp, the loose TXDs and DFFs
// under models, the COL files of models\coll, the IDE and IPL files of data
// and carmods.dat. With the content complete the game opens none of them.
namespace autotest {

// A path relative to the game directory as a comparison key: lower case,
// '/' separators, no "./" segments and no leading separator.
std::string GamePathKey(std::string_view relativePath);

// True for a legacy file, given its path relative to the game directory in
// any case and with either separator.
bool IsLegacyFile(std::string_view relativePath);

}  // namespace autotest
