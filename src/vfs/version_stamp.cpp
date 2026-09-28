#include "vfs/version_stamp.h"

#include "core/log.h"
#include "core/pattern_hook.h"
#include "game/loader_addresses.h"

#include <cstring>

namespace vfs {
namespace {

using ValidateVersionFunction = void(__cdecl*)();

constexpr char kVersionText[] = "Version 1.0";

ValidateVersionFunction g_validateVersion = nullptr;

// Leaves the version text as the vanilla function does after reading the
// stamp: strncpy of the text into the 64-character buffer.
void __cdecl ValidateVersionHook() {
    char* text = reinterpret_cast<char*>(game::kVersionText);
    std::memset(text, 0, game::kVersionTextSize);
    std::memcpy(text, kVersionText, sizeof(kVersionText));
}

}  // namespace

bool CreateVersionHook() {
    if (*reinterpret_cast<const char*>(game::kVersionText) != '\0') {
        core::Log("vfs: the version check already read models\\coll\\peds.col");
        return false;
    }
    if (!core::CreatePatternHook(game::kValidateVersion,
                                 reinterpret_cast<void*>(&ValidateVersionHook),
                                 reinterpret_cast<void**>(&g_validateVersion))) {
        core::Log("vfs: the version check reads models\\coll\\peds.col");
        return false;
    }
    return true;
}

}  // namespace vfs
