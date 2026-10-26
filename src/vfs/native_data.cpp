#include "vfs/native_data.h"

#include "core/hook.h"
#include "core/call_redirect.h"
#include "core/log.h"
#include "core/module.h"
#include "core/pattern_hook.h"
#include "game/data_addresses.h"
#include "game/ui_addresses.h"
#include "registry/content_scan.h"
#include "vfs/native_data_path.h"
#include "vfs/native_failure.h"

#include <cerrno>
#include <cstring>
#include <string>

namespace vfs {
namespace {

using OpenFunction = void*(__cdecl*)(const char*, const char*);
OpenFunction g_open = nullptr;
OpenFunction g_loadOpen = nullptr;
std::string g_root;

void* OpenData(const char* path, const char* mode, OpenFunction original) {
    const char* directory = reinterpret_cast<const char*>(game::kFileMgrDirectory);
    const size_t size = strnlen(directory, game::kFileMgrDirectorySize);
    if (path && mode && size < game::kFileMgrDirectorySize) {
        const std::string logical = NativeFilePath(path, std::string_view(directory, size),
                                                   g_root, mode);
        if (!logical.empty()) {
            const registry::Content* content = registry::WaitForContent();
            RequireNativeContent(content);
            const FileEntry* file = content ? content->files.Find(logical) : nullptr;
            if (file) {
                const std::string physical = core::Narrow(file->physical);
                core::Log("native: %s comes from %s", logical.c_str(), physical.c_str());
                void* opened = original(physical.c_str(), mode);
                if (!opened) {
                    StopForNativeFile(logical);
                }
                return opened;
            }
            core::Log("native: no layer provides %s", logical.c_str());
            errno = ENOENT;
            return nullptr;
        }
    }
    return original(path, mode);
}

void* __cdecl OpenHook(const char* path, const char* mode) {
    return OpenData(path, mode, g_open);
}

void* __cdecl LoadOpenHook(const char* path, const char* mode) {
    return OpenData(path, mode, g_loadOpen);
}

}  // namespace

bool InstallNativeDataHook() {
    g_root = core::Narrow(core::GameDirectory());
    if (!core::CreatePatternHook(game::kFileMgrOpen, reinterpret_cast<void*>(&OpenHook),
                                 reinterpret_cast<void**>(&g_open))) {
        return false;
    }
    if (!core::ApplyQueuedHooks()) {
        return false;
    }
    return core::RedirectCall(game::kFileMgrLoadOpen, reinterpret_cast<void*>(&LoadOpenHook),
                              reinterpret_cast<void**>(&g_loadOpen));
}

}  // namespace vfs
