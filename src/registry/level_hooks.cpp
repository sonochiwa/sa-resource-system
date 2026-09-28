#include "registry/level_hooks.h"

#include "core/log.h"
#include "core/pattern_hook.h"
#include "game/loader_addresses.h"
#include "registry/content_scan.h"
#include "registry/level_file.h"
#include "registry/model_feed.h"

#include <windows.h>

#include <cstring>
#include <string>

namespace registry {
namespace {

using PathFunction = void(__cdecl*)(const char*);

// The scan starts when the plugin loads and normally ends long before the
// player starts a game; this only bounds a pathological wait.
constexpr uint32_t kScanTimeoutMilliseconds = 120000;
// The level files CGame::Initialise loads; maps/<name> of the content
// replaces each.
constexpr const char* kLevelFiles[] = {"default.dat", "gta.dat"};

PathFunction g_loadLevel = nullptr;
PathFunction g_loadObjectTypes = nullptr;
bool g_activated = false;

// The level file name the path ends in, or nullptr.
const char* LevelName(const char* path) {
    const size_t length = std::strlen(path);
    for (const char* level : kLevelFiles) {
        const size_t name = std::strlen(level);
        if (length >= name && _stricmp(path + length - name, level) == 0 &&
            (length == name || path[length - name - 1] == '\\' ||
             path[length - name - 1] == '/')) {
            return level;
        }
    }
    return nullptr;
}

void __cdecl LoadLevelHook(const char* path) {
    if (!g_activated) {
        g_activated = true;
        ActivateContent(kScanTimeoutMilliseconds);
    }
    const Content* content = ActiveContent();
    const char* level = LevelName(path);
    std::string generated;
    if (content && level && WriteLevelFile(*content, level, generated)) {
        g_loadLevel(generated.c_str());
        return;
    }
    g_loadLevel(path);
}

// LoadLevel passes a pointer into the line buffer the IDE reading reuses, so
// the name is copied first.
void __cdecl LoadObjectTypesHook(const char* path) {
    const std::string name = path;
    if (GetFileAttributesA(name.c_str()) == INVALID_FILE_ATTRIBUTES) {
        core::Log("registry: %s is missing; skipped", name.c_str());
        return;
    }
    const size_t before = ReplacedLineCount();
    g_loadObjectTypes(path);
    const size_t replaced = ReplacedLineCount() - before;
    if (replaced != 0) {
        core::Log("registry: %s: %u lines replaced by asset.json", name.c_str(),
                  static_cast<unsigned>(replaced));
    }
}

}  // namespace

bool CreateLevelHooks() {
    if (!core::CreatePatternHook(game::kLoadLevel, reinterpret_cast<void*>(&LoadLevelHook),
                                 reinterpret_cast<void**>(&g_loadLevel))) {
        core::Log("registry: level hooks not installed");
        return false;
    }
    if (!core::CreatePatternHook(game::kLoadObjectTypes,
                                 reinterpret_cast<void*>(&LoadObjectTypesHook),
                                 reinterpret_cast<void**>(&g_loadObjectTypes))) {
        core::RemovePatternHook(game::kLoadLevel);
        core::Log("registry: level hooks not installed");
        return false;
    }
    return true;
}

}  // namespace registry
