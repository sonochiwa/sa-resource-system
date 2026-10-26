#include "vfs/native_data_path.h"

#include "vfs/logical_path.h"

#include <filesystem>

namespace vfs {

bool IsNativeDataFile(std::string_view path) {
    const std::string key = PathKey(path);
    if (key.compare(0, 5, "data/") != 0 || !IsValidLogicalPath(key) ||
        key == "data/default.dat" || key == "data/gta.dat" || key == "data/carmods.dat" ||
        LastSegment(key) == "thumbs.db" || LastSegment(key) == "desktop.ini") {
        return false;
    }
    const std::string extension = std::filesystem::path(key).extension().string();
    for (const char* converted : {".img", ".dff", ".txd", ".ifp", ".col", ".ide", ".ipl"}) {
        if (extension == converted) {
            return false;
        }
    }
    return true;
}

bool IsNativeTextFile(std::string_view path) {
    const std::string key = PathKey(path);
    return key.compare(0, 5, "text/") == 0 && IsValidLogicalPath(key) &&
           std::filesystem::path(key).extension() == ".gxt";
}

std::string NativeFilePath(std::string_view path, std::string_view directory,
                           std::string_view gameRoot, std::string_view mode) {
    if (path.empty() || mode.empty() || mode.front() != 'r' ||
        mode.find('+') != std::string_view::npos || gameRoot.empty()) {
        return {};
    }
    namespace fs = std::filesystem;
    const fs::path input{std::string(path)};
    const fs::path base{std::string(directory.empty() ? gameRoot : directory)};
    const std::string full = PathKey((input.is_absolute() ? input : base / input)
                                         .lexically_normal().generic_string());
    std::string root = PathKey(fs::path(std::string(gameRoot)).lexically_normal().generic_string());
    if (root.back() != '/') {
        root += '/';
    }
    if (full.compare(0, root.size(), root) != 0) {
        return {};
    }
    const std::string relative = full.substr(root.size());
    return IsNativeDataFile(relative) || IsNativeTextFile(relative) ? relative : std::string();
}

}  // namespace vfs
