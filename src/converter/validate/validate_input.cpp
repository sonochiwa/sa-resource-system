#include "converter/validate/validate_input.h"

#include "core/module.h"
#include "vfs/asset_paths.h"
#include "vfs/logical_path.h"
#include "vfs/zip_extract.h"

#include <windows.h>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <system_error>

namespace validate {
namespace {

namespace fs = std::filesystem;

// Top-level folders of the content layout (format.md 3); the folder above
// the nearest one is the root of the layer an asset directory belongs to.
constexpr const char* kCategories[] = {
    "vehicles", "peds", "weapons", "objects", "maps", "cutscene", "clothes",
    "anim", "anims", "textures", "ui", "data", "collision", "paths", "recordings", "scripts",
};

std::string Lower(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

bool IsDirectory(const fs::path& path) {
    std::error_code ignored;
    return fs::is_directory(path, ignored);
}

bool SamePath(const fs::path& a, const fs::path& b) {
    std::error_code ignored;
    return fs::equivalent(a, b, ignored);
}

fs::path Absolute(const std::wstring& path) {
    std::error_code ignored;
    fs::path absolute = fs::absolute(fs::path(path), ignored).lexically_normal();
    while (absolute.has_relative_path() && !absolute.has_filename()) {
        absolute = absolute.parent_path();
    }
    return absolute;
}

// The nearest ancestor holding content, or empty.
fs::path FindGameDirectory(const fs::path& start) {
    for (fs::path dir = start; !dir.empty(); dir = dir.parent_path()) {
        if (IsDirectory(dir / "content")) {
            return dir;
        }
        if (dir == dir.parent_path()) {
            break;
        }
    }
    return {};
}

bool IsCategory(const fs::path& dir) {
    const std::string name = Lower(core::Narrow(dir.filename().wstring()));
    return std::find_if(std::begin(kCategories), std::end(kCategories), [&](const char* c) {
               return name == c;
           }) != std::end(kCategories);
}

// The layer root and logical path of a directory inside a content layout.
bool InferLogicalPath(const fs::path& dir, fs::path& root, std::string& path) {
    for (fs::path ancestor = dir.parent_path(); ancestor.has_relative_path();
         ancestor = ancestor.parent_path()) {
        if (IsCategory(ancestor)) {
            root = ancestor.parent_path();
            path = core::Narrow(fs::relative(dir, root).generic_wstring());
            return true;
        }
    }
    return false;
}

std::wstring MakeScratch() {
    wchar_t temp[MAX_PATH] = {};
    GetTempPathW(MAX_PATH, temp);
    return std::wstring(temp) + L"ResourceConverter-validate-" +
           std::to_wstring(GetCurrentProcessId());
}

void AddBase(const fs::path& base, ValidationInput& input) {
    if (!base.empty() && IsDirectory(base)) {
        input.layers.push_back({"base", base.wstring()});
        input.hasBase = true;
    }
}

// Adds the layer that holds the checked content, or targets the base when
// the content is the base itself.
void AddTarget(const std::string& name, const fs::path& root, ValidationInput& input) {
    if (input.hasBase && SamePath(root, input.layers.front().root)) {
        input.targets.push_back(0);
        return;
    }
    input.layers.push_back({name, root.wstring()});
    input.targets.push_back(static_cast<uint32_t>(input.layers.size() - 1));
}

bool ResolveGameDirectory(const fs::path& game, ValidationInput& input) {
    input.scratch = MakeScratch();
    input.layers = vfs::DiscoverLayers(game.wstring(), input.scratch, input.notes);
    input.hasBase = IsDirectory(game / "content");
    for (uint32_t i = 1; i < input.layers.size(); ++i) {
        input.targets.push_back(i);
    }
    input.description = "the mods of " + core::Narrow(game.wstring()) + " in load order";
    return true;
}

bool ResolveZip(const fs::path& zip, ValidationInput& input, std::string& error) {
    input.scratch = MakeScratch();
    const std::wstring target = input.scratch + L"\\" + zip.filename().wstring();
    if (!vfs::ExtractZip(zip.wstring(), target, error)) {
        error = core::Narrow(zip.filename().wstring()) + ": " + error;
        return false;
    }
    AddTarget(core::Narrow(zip.filename().wstring()), vfs::ZipModRoot(target), input);
    input.description = "zip mod " + core::Narrow(zip.filename().wstring());
    return true;
}

// A texture folder: the directory that holds asset.json.
void ResolveTextureFolder(const fs::path& dir, ValidationInput& input) {
    fs::path root;
    std::string path;
    if (!InferLogicalPath(dir, root, path)) {
        root = dir.parent_path();
        path = core::Narrow(dir.filename().wstring());
        input.notes.push_back("warning: " + core::Narrow(dir.wstring()) +
                              " is not inside a content folder (ui, textures, ...); checked as " +
                              path);
    }
    AddTarget(core::Narrow(root.filename().wstring()), root, input);
    input.assetPath = path;
    input.description = "texture folder " + path;
}

// An asset glb is checked as the asset its path names (format.md 3); a glb
// outside the category folders on its own.
void ResolveGlb(const fs::path& glb, ValidationInput& input) {
    fs::path root;
    std::string path;
    if (InferLogicalPath(glb, root, path) &&
        vfs::AssetCategoryOf(path) != vfs::AssetCategory::kNone) {
        AddTarget(core::Narrow(root.filename().wstring()), root, input);
        input.assetPath = vfs::AssetPathOf(path);
        input.description = "asset " + input.assetPath;
        return;
    }
    input.looseGlb = glb.wstring();
    if (InferLogicalPath(glb, root, path)) {
        AddTarget(core::Narrow(root.filename().wstring()), root, input);
        input.looseGlbPath = path;
        input.targets.clear();
    }
    input.description = "glb " + core::Narrow(glb.filename().wstring()) +
                        " outside the category folders";
}

}  // namespace

bool ValidationInput::IsTarget(uint32_t layer) const {
    return std::find(targets.begin(), targets.end(), layer) != targets.end();
}

bool ResolveInput(const InputOptions& options, ValidationInput& input, std::string& error) {
    const fs::path path = Absolute(options.path);
    std::error_code ignored;
    if (!fs::exists(path, ignored)) {
        error = core::Narrow(path.wstring()) + " does not exist";
        return false;
    }
    fs::path game = options.gameDirectory.empty() ? FindGameDirectory(path)
                                                  : Absolute(options.gameDirectory);
    const std::string extension = Lower(core::Narrow(path.extension().wstring()));
    const bool isMods = IsDirectory(path) && Lower(core::Narrow(path.filename().wstring())) ==
                                                 "mods";
    if (options.baseDirectory.empty() && !game.empty() &&
        (SamePath(path, game) || (isMods && SamePath(path.parent_path(), game)))) {
        input.idsFile = (game / "mods" / "ids.json").wstring();
        return ResolveGameDirectory(game, input);
    }
    AddBase(options.baseDirectory.empty() ? (game.empty() ? fs::path() : game / "content")
                                          : Absolute(options.baseDirectory),
            input);
    if (!game.empty()) {
        input.idsFile = (game / "mods" / "ids.json").wstring();
    }
    if (extension == ".zip") {
        return ResolveZip(path, input, error);
    }
    if (extension == ".glb") {
        ResolveGlb(path, input);
        return true;
    }
    const fs::path dir = extension == ".json" ? path.parent_path() : path;
    if (fs::exists(dir / "asset.json", ignored)) {
        ResolveTextureFolder(dir, input);
        return true;
    }
    if (!IsDirectory(dir)) {
        error = core::Narrow(path.wstring()) + " is not a mod folder, zip, texture folder or glb";
        return false;
    }
    AddTarget(core::Narrow(dir.filename().wstring()), dir, input);
    input.description = (input.targets.front() == 0 && input.hasBase ? "base content " : "mod ") +
                        core::Narrow(dir.wstring());
    return true;
}

void ReleaseInput(ValidationInput& input) {
    if (!input.scratch.empty()) {
        std::error_code ignored;
        fs::remove_all(input.scratch, ignored);
    }
}

}  // namespace validate
