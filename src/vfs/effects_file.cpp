#include "vfs/effects_file.h"

#include "core/call_redirect.h"
#include "core/log.h"
#include "core/module.h"
#include "game/effects_addresses.h"
#include "registry/content_scan.h"
#include "vfs/logical_path.h"
#include "vfs/native_failure.h"

#include <string>

namespace vfs {
namespace {

using OpenFunction = void*(__cdecl*)(const char*, const char*);
OpenFunction g_openProject = nullptr;

void* __cdecl OpenProjectHook(const char* path, const char* mode) {
    if (path && PathKey(path) == "models/effects.fxp") {
        // FX initializes before LoadLevel activates the registry. Wait for
        // the scan without publishing the content to other loaders early.
        const registry::Content* content = registry::WaitForContent();
        RequireNativeContent(content);
        const FileEntry* file = content ? content->files.Find("data/effects.fxp") : nullptr;
        if (file) {
            const std::string physical = core::Narrow(file->physical);
            core::Log("effects: project comes from %s", physical.c_str());
            if (void* opened = g_openProject(physical.c_str(), mode)) {
                return opened;
            }
        }
        StopForNativeFile("data/effects.fxp");
    }
    return g_openProject(path, mode);
}

}  // namespace

bool RedirectEffectsProject() {
    return core::RedirectCall(game::kEffectsProjectOpenCall,
                              reinterpret_cast<void*>(&OpenProjectHook),
                              reinterpret_cast<void**>(&g_openProject));
}

}  // namespace vfs
