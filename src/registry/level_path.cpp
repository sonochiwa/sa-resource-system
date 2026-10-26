#include "registry/level_path.h"

#include "core/file.h"
#include "core/log.h"
#include "core/module.h"
#include "game/loader_addresses.h"
#include "vfs/logical_path.h"

#include <cstring>
#include <vector>

namespace registry {
namespace {

bool Stage(const Content& content, const vfs::FileEntry& file, const char* level,
            size_t ordinal, std::string& relative) {
    if (std::strcmp(level, "default.dat") != 0 && std::strcmp(level, "gta.dat") != 0) {
        return false;
    }
    const std::string alias = LevelPathAlias(file.path, level, ordinal);
    const std::string local = alias.substr(std::strlen("cache\\"));
    if (!LevelPathFits(alias)) {
        core::Log("registry: %s cannot fit a native level path with its original basename",
                  file.path.c_str());
        return false;
    }
    std::vector<uint8_t> bytes;
    if (!core::ReadWholeFile(file.physical, bytes) ||
        !core::WriteWholeFile(content.cacheDirectory + L"\\" + core::Widen(local), bytes)) {
        core::Log("registry: cannot stage level path %s", file.path.c_str());
        return false;
    }
    core::Log("registry: level path %s staged as %s", file.path.c_str(), alias.c_str());
    relative = alias;
    return true;
}

}  // namespace

size_t LevelPathStart(const std::string& line) {
    for (const char* keyword : {"IDE", "IPL", "IMG", "TEXDICTION", "MODELFILE", "HIERFILE",
                                "COLFILE"}) {
        const size_t length = std::strlen(keyword);
        if (line.compare(0, length, keyword) != 0 || line.size() <= length ||
            line[length] != ' ') {
            continue;
        }
        size_t start = length + 1;
        if (std::strcmp(keyword, "COLFILE") == 0) {
            start = line.find(' ', start);
            start = start == std::string::npos ? start : start + 1;
        }
        return start;
    }
    return std::string::npos;
}

bool LevelPathFits(const std::string& path) {
    return path.size() + game::kLevelPathEndingBytes < game::kLevelPathBufferBytes;
}

bool LevelPathBounded(const std::string& line) {
    return line.compare(0, 4, "IPL ") == 0 || line.compare(0, 11, "TEXDICTION ") == 0;
}

std::string LevelPathAlias(const std::string& logical, const char* level, size_t ordinal) {
    return std::string("cache\\l\\") + level[0] + std::to_string(ordinal) + "\\" +
           std::string(vfs::LastSegment(logical));
}

bool ResolveLevelPath(const Content& content, const std::string& logical,
                      const char* level, size_t ordinal, std::string& relative, bool bounded) {
    const vfs::FileEntry* file = content.files.Find(logical);
    if (!file) {
        return false;
    }
    const std::wstring& root = content.gameDirectory;
    std::wstring path = file->physical;
    if (path.size() > root.size() + 1 && _wcsnicmp(path.c_str(), root.c_str(), root.size()) == 0 &&
        (path[root.size()] == L'\\' || path[root.size()] == L'/')) {
        path = path.substr(root.size() + 1);
    }
    const std::string resolved = core::Narrow(path);
    if (!bounded || LevelPathFits(resolved)) {
        relative = resolved;
        return true;
    }
    return Stage(content, *file, level, ordinal, relative);
}

}  // namespace registry
