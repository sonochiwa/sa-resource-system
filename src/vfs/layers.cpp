#include "vfs/layers.h"

#include "core/file.h"
#include "core/json.h"
#include "core/module.h"
#include "vfs/asset_paths.h"
#include "vfs/logical_path.h"
#include "vfs/zip_extract.h"

#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <map>

namespace vfs {
namespace {

std::string LowerName(const std::string& name) {
    return PathKey(name);
}

// A zip's name without ".zip", which must differ from every folder name.
std::string Stem(const ModSource& mod) {
    const std::string key = LowerName(mod.name);
    return mod.zip && key.size() > 4 ? key.substr(0, key.size() - 4) : key;
}

bool EndsWithZip(const std::wstring& name) {
    return name.size() > 4 && _wcsicmp(name.c_str() + name.size() - 4, L".zip") == 0;
}

std::vector<ModSource> FindMods(const std::wstring& modsDirectory) {
    std::vector<ModSource> found;
    for (const std::wstring& name : core::ListSubdirectories(modsDirectory)) {
        found.push_back({core::Narrow(name), modsDirectory + L"\\" + name, false});
    }
    for (const std::wstring& name : core::ListFiles(modsDirectory, L"*.zip")) {
        if (EndsWithZip(name)) {
            found.push_back({core::Narrow(name), modsDirectory + L"\\" + name, true});
        }
    }
    return found;
}

}  // namespace

// A lone content folder belongs to the logical path, not to a wrapper.
std::wstring ZipModRoot(const std::wstring& directory) {
    const std::vector<std::wstring> directories = core::ListSubdirectories(directory);
    const std::vector<std::wstring> files = core::ListFiles(directory, L"*");
    if (directories.size() == 1 && files.empty() &&
        !IsContentFolder(core::Narrow(directories[0]))) {
        return directory + L"\\" + directories[0];
    }
    return directory;
}

std::vector<ModSource> OrderMods(std::vector<ModSource> found,
                                 const std::vector<std::string>* order,
                                 std::vector<std::string>& notes) {
    std::map<std::string, size_t> stems;
    for (const ModSource& mod : found) {
        ++stems[Stem(mod)];
    }
    std::vector<ModSource> usable;
    for (ModSource& mod : found) {
        if (stems[Stem(mod)] > 1) {
            notes.push_back("error: mods\\" + mod.name +
                            ": a folder and a zip share this name; neither is loaded");
            continue;
        }
        usable.push_back(std::move(mod));
    }
    std::sort(usable.begin(), usable.end(), [](const ModSource& a, const ModSource& b) {
        return LowerName(a.name) < LowerName(b.name);
    });
    if (!order) {
        return usable;
    }

    std::vector<ModSource> ordered;
    std::vector<bool> taken(usable.size(), false);
    for (const std::string& name : *order) {
        bool matched = false;
        for (size_t i = 0; i < usable.size() && !matched; ++i) {
            if (!taken[i] && EqualsIgnoreCase(usable[i].name, name)) {
                ordered.push_back(usable[i]);
                taken[i] = true;
                matched = true;
            }
        }
        if (!matched) {
            notes.push_back("warning: load-order.json lists " + name + ", which is not in mods");
        }
    }
    for (size_t i = 0; i < usable.size(); ++i) {
        if (!taken[i]) {
            notes.push_back("warning: mods\\" + usable[i].name +
                            " is not in load-order.json; loaded after the listed mods");
            ordered.push_back(usable[i]);
        }
    }
    return ordered;
}

bool ReadLoadOrder(const std::wstring& path, std::vector<std::string>& order,
                   std::vector<std::string>& notes) {
    if (!core::FileExists(path)) {
        return false;
    }
    std::vector<uint8_t> bytes;
    core::JsonValue root;
    std::string error;
    if (!core::ReadWholeFile(path, bytes) ||
        !core::ParseJson(reinterpret_cast<const char*>(bytes.data()), bytes.size(), root,
                         error) ||
        !root.IsObject()) {
        notes.push_back("error: mods\\load-order.json is not JSON (" + error +
                        "); mods load alphabetically");
        return false;
    }
    const core::JsonValue* list = root.Find("order");
    if (!list || !list->IsArray()) {
        notes.push_back("error: mods\\load-order.json has no order array; mods load "
                        "alphabetically");
        return false;
    }
    for (const core::JsonValue& item : list->Items()) {
        if (item.IsString()) {
            order.push_back(item.AsString(""));
        }
    }
    return true;
}

std::vector<Layer> DiscoverLayers(const std::wstring& gameDirectory,
                                  const std::wstring& cacheDirectory,
                                  std::vector<std::string>& notes) {
    std::vector<Layer> layers;
    layers.push_back({"base", gameDirectory + L"\\content"});

    const std::wstring modsDirectory = gameDirectory + L"\\mods";
    std::vector<std::string> order;
    const bool hasOrder = ReadLoadOrder(modsDirectory + L"\\load-order.json", order, notes);
    for (const ModSource& mod :
         OrderMods(FindMods(modsDirectory), hasOrder ? &order : nullptr, notes)) {
        if (!mod.zip) {
            layers.push_back({mod.name, mod.path});
            continue;
        }
        const std::wstring target = cacheDirectory + L"\\mods\\" + core::Widen(mod.name);
        std::string error;
        if (!ExtractZip(mod.path, target, error)) {
            notes.push_back("error: mods\\" + mod.name + ": " + error + "; not loaded");
            continue;
        }
        layers.push_back({mod.name, ZipModRoot(target)});
    }
    return layers;
}

}  // namespace vfs
