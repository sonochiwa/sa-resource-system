#include "registry/level_file.h"

#include "core/file.h"
#include "core/log.h"
#include "core/module.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <system_error>
#include <vector>

namespace registry {
namespace {

constexpr char kLevelFile[] = "maps/gta.dat";
constexpr char kGeneratedName[] = "gta.dat";

// Keywords followed by a path; COLFILE puts a slot number first.
constexpr const char* kPathKeywords[] = {"IDE",       "IPL",      "IMG",     "TEXDICTION",
                                         "MODELFILE", "HIERFILE", "COLFILE"};

std::vector<std::string> SplitLines(const std::vector<uint8_t>& bytes) {
    std::vector<std::string> lines;
    std::string line;
    for (uint8_t byte : bytes) {
        if (byte == '\n') {
            lines.push_back(line);
            line.clear();
        } else if (byte != '\r') {
            line += static_cast<char>(byte);
        }
    }
    if (!line.empty()) {
        lines.push_back(line);
    }
    return lines;
}

// The start of the path in a line such as "IPL maps/la/LAe.IPL", or npos.
size_t PathStart(const std::string& line) {
    for (const char* keyword : kPathKeywords) {
        const size_t length = std::char_traits<char>::length(keyword);
        if (line.compare(0, length, keyword) != 0 || line.size() <= length ||
            line[length] != ' ') {
            continue;
        }
        size_t start = length + 1;
        if (std::string(keyword) == "COLFILE") {
            start = line.find(' ', start);
            start = start == std::string::npos ? start : start + 1;
        }
        return start;
    }
    return std::string::npos;
}

bool Resolve(const Content& content, const std::string& logical, std::string& relative) {
    const vfs::FileEntry* file = content.files.Find(logical);
    if (!file) {
        return false;
    }
    const std::wstring& root = content.gameDirectory;
    std::wstring path = file->physical;
    if (path.size() > root.size() + 1 && _wcsnicmp(path.c_str(), root.c_str(), root.size()) == 0) {
        path = path.substr(root.size() + 1);
    }
    relative = core::Narrow(path);
    return true;
}

// The IMG line of the cutscene models is dropped when the content provides
// them and models loaded by name come from the virtual file system, so the
// game never opens that archive.
bool ReplacedImage(const Content& content, const std::string& line) {
    constexpr char kImage[] = "IMG ";
    constexpr char kCutsceneImage[] = "MODELS\\CUTSCENE.IMG";
    constexpr char kCutsceneModels[] = "cutscene/models/";
    if (!NamedModelsServed() || line.compare(0, sizeof(kImage) - 1, kImage) != 0) {
        return false;
    }
    std::string path = line.substr(sizeof(kImage) - 1);
    std::replace(path.begin(), path.end(), '/', '\\');
    if (_stricmp(path.c_str(), kCutsceneImage) != 0) {
        return false;
    }
    for (const Asset& asset : content.assets.Assets()) {
        if (asset.loadedByName && asset.key.compare(0, sizeof(kCutsceneModels) - 1,
                                                    kCutsceneModels) == 0) {
            return true;
        }
    }
    return false;
}

bool WriteText(const std::wstring& path, const std::string& text) {
    std::error_code code;
    std::filesystem::create_directories(std::filesystem::path(path).parent_path(), code);
    FILE* file = _wfopen(path.c_str(), L"wb");
    if (!file) {
        return false;
    }
    const bool written = std::fwrite(text.data(), 1, text.size(), file) == text.size();
    return std::fclose(file) == 0 && written;
}

}  // namespace

bool WriteLevelFile(const Content& content, std::string& relativePath) {
    const vfs::FileEntry* source = content.files.Find(kLevelFile);
    std::vector<uint8_t> bytes;
    if (!source || !core::ReadWholeFile(source->physical, bytes)) {
        core::Log("registry: no %s; the game reads data\\gta.dat", kLevelFile);
        return false;
    }
    std::string text;
    size_t resolved = 0;
    for (const std::string& line : SplitLines(bytes)) {
        if (ReplacedImage(content, line)) {
            core::Log("registry: %s: %s dropped; the cutscene models come from the content",
                      kLevelFile, line.c_str());
            continue;
        }
        const size_t start = PathStart(line);
        std::string out = line;
        if (start != std::string::npos && line.find('/', start) != std::string::npos) {
            std::string relative;
            if (!Resolve(content, line.substr(start), relative)) {
                core::Log("registry: %s: %s names a file no layer provides; the game reads "
                          "data\\gta.dat",
                          kLevelFile, line.c_str());
                return false;
            }
            out = line.substr(0, start) + relative;
            ++resolved;
        }
        text += out + "\r\n";
    }
    const std::wstring target = content.cacheDirectory + L"\\" + core::Widen(kGeneratedName);
    if (!WriteText(target, text)) {
        core::Log("registry: cannot write %s", core::Narrow(target).c_str());
        return false;
    }
    relativePath = "cache\\" + std::string(kGeneratedName);
    core::Log("registry: level file %s from %s (%s), %u paths resolved", relativePath.c_str(),
              kLevelFile, content.files.Layers()[source->layer].name.c_str(),
              static_cast<unsigned>(resolved));
    return true;
}

}  // namespace registry
