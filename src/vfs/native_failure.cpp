#include "vfs/native_failure.h"

#include "core/log.h"
#include "core/module.h"
#include "registry/content_scan.h"
#include "vfs/native_requirements.h"

#include <windows.h>

#include <mutex>

namespace vfs {

[[noreturn]] void StopForNativeFile(const std::string& path) {
    core::Log("native: required content unavailable: %s", path.c_str());
    const std::wstring message = L"Required Resource System content is missing or unreadable:\n\n" +
        core::Widen(path) + L"\n\nRun ResourceConverter convert-data from your original game files, "
        L"then validate the game folder. Original data/text/models paths are not supported.";
    MessageBoxW(nullptr, message.c_str(), L"Resource System", MB_OK | MB_ICONERROR);
    ExitProcess(ERROR_FILE_NOT_FOUND);
}

void RequireNativeContent(const registry::Content* content) {
    static std::once_flag checked;
    std::call_once(checked, [content] {
        if (!content) {
            StopForNativeFile("content");
        }
        const auto missing = MissingNativeFiles(content->files);
        if (!missing.empty()) {
            StopForNativeFile(missing.front());
        }
    });
}

}  // namespace vfs
