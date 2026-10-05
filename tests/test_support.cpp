#include "test_support.h"

#include "registry/asset_registry.h"
#include "registry/id_table.h"
#include "vfs/file_index.h"
#include "vfs/index_cache.h"
#include "vfs/layers.h"

#include "miniz.h"

#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <system_error>

namespace tests {
namespace {

int g_failures = 0;
std::vector<std::wstring> g_directories;

}  // namespace

void Check(bool ok, const std::string& what) {
    if (!ok) {
        ++g_failures;
        std::printf("  FAILED: %s\n", what.c_str());
    }
}

int FailureCount() {
    return g_failures;
}

bool HasNote(const std::vector<std::string>& notes, const std::string& text) {
    for (const std::string& note : notes) {
        if (note.find(text) != std::string::npos) {
            return true;
        }
    }
    return false;
}

std::wstring TemporaryDirectory(const wchar_t* name) {
    wchar_t base[MAX_PATH] = {};
    GetTempPathW(MAX_PATH, base);
    const std::wstring path = std::wstring(base) + L"ResourceSystemTests\\" + name + L"-" +
                              std::to_wstring(GetCurrentProcessId());
    std::error_code code;
    std::filesystem::remove_all(path, code);
    std::filesystem::create_directories(path, code);
    g_directories.push_back(path);
    return path;
}

void RemoveTemporaryDirectories() {
    std::error_code code;
    for (const std::wstring& directory : g_directories) {
        std::filesystem::remove_all(directory, code);
    }
}

void WriteFile(const std::wstring& path, const std::string& contents) {
    std::error_code code;
    std::filesystem::create_directories(std::filesystem::path(path).parent_path(), code);
    FILE* file = _wfopen(path.c_str(), L"wb");
    if (file) {
        std::fwrite(contents.data(), 1, contents.size(), file);
        std::fclose(file);
    }
}

std::string ReadFile(const std::wstring& path) {
    std::string contents;
    FILE* file = _wfopen(path.c_str(), L"rb");
    if (!file) {
        return contents;
    }
    char buffer[4096];
    size_t read = 0;
    while ((read = std::fread(buffer, 1, sizeof(buffer), file)) > 0) {
        contents.append(buffer, read);
    }
    std::fclose(file);
    return contents;
}

bool Exists(const std::wstring& path) {
    return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
}

bool WriteZip(const std::wstring& path,
              const std::vector<std::pair<std::string, std::string>>& entries, int level) {
    mz_zip_archive zip = {};
    if (!mz_zip_writer_init_heap(&zip, 0, 0)) {
        return false;
    }
    bool ok = true;
    for (const auto& [name, contents] : entries) {
        ok = ok && mz_zip_writer_add_mem(&zip, name.c_str(), contents.data(), contents.size(),
                                         static_cast<mz_uint>(level)) != 0;
    }
    void* buffer = nullptr;
    size_t size = 0;
    ok = ok && mz_zip_writer_finalize_heap_archive(&zip, &buffer, &size);
    if (ok) {
        WriteFile(path, std::string(static_cast<const char*>(buffer), size));
    }
    mz_zip_writer_end(&zip);
    return ok;
}

std::string MakeGlb(const std::string& json) {
    std::string chunk = json;
    while (chunk.size() % 4 != 0) {
        chunk += ' ';
    }
    const uint32_t header[5] = {0x46546C67, 2, static_cast<uint32_t>(20 + chunk.size()),
                                static_cast<uint32_t>(chunk.size()), 0x4E4F534A};
    return std::string(reinterpret_cast<const char*>(header), sizeof(header)) + chunk;
}

std::string MakeGlb(const std::string& json, const std::string& binary) {
    std::string bin = binary;
    while (bin.size() % 4 != 0) {
        bin += '\0';
    }
    std::string glb = MakeGlb(json);
    const uint32_t chunk[2] = {static_cast<uint32_t>(bin.size()), 0x004E4942};
    glb += std::string(reinterpret_cast<const char*>(chunk), sizeof(chunk)) + bin;
    const uint32_t length = static_cast<uint32_t>(glb.size());
    glb.replace(8, sizeof(length), reinterpret_cast<const char*>(&length), sizeof(length));
    return glb;
}

std::string AssetGlb(const std::string& data, const std::string& members) {
    const size_t open = data.find('{');
    const size_t close = data.rfind('}');
    std::string inner = open != std::string::npos && close > open
                            ? data.substr(open + 1, close - open - 1)
                            : std::string();
    inner.erase(0, inner.find_first_not_of(" \n"));
    return MakeGlb(R"({"asset":{"version":"2.0"},"scenes":[{"nodes":[0]}],"scene":0,)"
                   R"("nodes":[{"name":"root","extras":{"gtasa":{"role":"root")" +
                   (inner.empty() ? std::string() : "," + inner) + "}}}]" +
                   (members.empty() ? std::string() : "," + members) + "}");
}

void BuildRegistry(const std::wstring& game, registry::AssetRegistry& assets,
                   std::vector<std::string>& notes) {
    const std::vector<vfs::Layer> layers = vfs::DiscoverLayers(game, game + L"\\cache", notes);
    vfs::FileIndex index;
    index.Build(layers, notes);
    vfs::IndexCache cache;
    cache.Load(game + L"\\cache\\index.bin");
    registry::IdTable ids;
    ids.Load(game + L"\\mods\\ids.json", notes);
    assets.Build(index, cache, ids, notes);
    cache.Save(game + L"\\cache\\index.bin");
    ids.Save(game + L"\\mods\\ids.json");
}

}  // namespace tests
