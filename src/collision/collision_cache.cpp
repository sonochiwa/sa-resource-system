#include "collision/collision_cache.h"

#include "collision/col_entry.h"
#include "collision/glb_collision.h"
#include "core/file.h"
#include "core/log.h"
#include "model/gltf_document.h"
#include "native/asset_stamps.h"
#include "native/native_store.h"
#include "vfs/logical_path.h"

#include <windows.h>

#include <string>
#include <utility>
#include <vector>

namespace collision {
namespace {

// The suffix of a member's asset stamp: its collision comes from the glb.
constexpr char kStampSuffix[] = "col";

bool CompileCopy(const std::wstring& glbPath, const std::string& name, uint16_t modelId,
                 std::vector<uint8_t>& bytes, std::string& error) {
    model::GltfDocument document;
    Model model;
    return document.Load(glbPath, error) &&
           BuildModel(document, kWorldObjectRules, model, error) &&
           WriteCol3(name, modelId, model, bytes, error);
}

std::string CompiledName(const std::string& archive) {
    return "collision/" + vfs::PathKey(archive);
}

}  // namespace

bool IsWorldObject(registry::AssetType type) {
    return type == registry::AssetType::kObject || type == registry::AssetType::kTimedObject ||
           type == registry::AssetType::kAnimatedObject;
}

uint64_t AssetCollisionStamp(const registry::Content& content, const registry::Asset& asset) {
    native::Stamp stamp("collision copies");
    for (const native::Target& copy : native::AssetTargets(content, asset, kStampSuffix, false)) {
        stamp.Add(copy.name).Add(copy.stamp);
    }
    return stamp.Value();
}

std::vector<uint8_t> CompileEntry(const registry::Asset& asset, const std::string& name,
                                  uint16_t modelId) {
    std::vector<std::pair<std::string, std::wstring>> copies = {{asset.layerName, asset.glbPath}};
    for (const registry::LowerSource& lower : asset.lower) {
        copies.push_back({lower.layerName, lower.glbPath});
    }
    std::vector<uint8_t> bytes;
    std::string error;
    for (const auto& [layer, glbPath] : copies) {
        if (CompileCopy(glbPath, name, modelId, bytes, error)) {
            return bytes;
        }
        core::Log("collision %s: the copy of layer %s cannot be compiled: %s",
                  asset.path.c_str(), layer.c_str(), error.c_str());
    }
    core::Log("collision %s: no copy compiles; the object has no collision", asset.path.c_str());
    WriteCol3(name, modelId, Model(), bytes, error);
    return bytes;
}

ArchiveResolver::ArchiveResolver(const registry::Content& content) : content_(content) {
    for (const registry::Asset& asset : content.assets.Assets()) {
        if (IsWorldObject(asset.type) && registry::IsServed(asset.type) &&
            !asset.glbPath.empty()) {
            members_.emplace(vfs::PathKey(asset.modelName), &asset);
        }
    }
}

ArchiveFile ArchiveResolver::Resolve(const vfs::FileEntry& source) const {
    const std::string archive(vfs::LastSegment(source.path));
    const ArchiveFile unchanged = {source.physical, source.size};
    std::vector<uint8_t> bytes;
    std::vector<Entry> entries;
    std::string error;
    if (!core::ReadWholeFile(source.physical, bytes) || !SplitArchive(bytes, entries, error)) {
        core::Log("collision %s: %s; streamed as it is", archive.c_str(),
                  error.empty() ? "cannot be read" : error.c_str());
        return unchanged;
    }
    std::vector<const registry::Asset*> members(entries.size(), nullptr);
    native::Stamp stamp("collision archive");
    stamp.Add(source.path).Add(source.size).Add(source.writeTime);
    bool any = false;
    for (size_t i = 0; i < entries.size(); ++i) {
        const auto found = members_.find(vfs::PathKey(entries[i].name));
        if (found != members_.end()) {
            members[i] = found->second;
            stamp.Add(i).Add(found->second->key).Add(AssetCollisionStamp(content_, *found->second));
            any = true;
        }
    }
    if (!any) {
        return unchanged;
    }
    native::StoredFile stored;
    if (native::Find(CompiledName(archive), stamp.Value(), stored)) {
        return {stored.path, stored.size};
    }
    const DWORD start = GetTickCount();
    std::vector<uint8_t> file;
    for (size_t i = 0; i < entries.size(); ++i) {
        const std::vector<uint8_t> entry =
            members[i] ? CompileEntry(*members[i], entries[i].name, entries[i].modelId)
                       : entries[i].bytes;
        file.insert(file.end(), entry.begin(), entry.end());
    }
    if (!native::SaveNow(CompiledName(archive), stamp.Value(), file, stored)) {
        core::Log("collision %s: the compiled archive cannot be written; streamed as it is",
                  archive.c_str());
        return unchanged;
    }
    core::Log("collision %s: compiled in %lu ms", archive.c_str(), GetTickCount() - start);
    return {stored.path, stored.size};
}

}  // namespace collision
