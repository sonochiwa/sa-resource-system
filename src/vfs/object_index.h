#pragma once

#include <cstdint>
#include <string>
#include <vector>

// World object and weapon assets of content\base: objects\<area>\<model>
// and weapons\<model>. The scan only lists directories; a manifest is read
// the first time the model with that name is asked for, on the game thread.
namespace vfs {

struct ObjectAsset {
    int32_t legacyId = -1;
    // The engine model name: the directory name.
    std::string modelName;
    // asset.json type: object, timedObject, animatedObject, clump or weapon.
    std::string type;
    std::wstring directory;
    std::wstring glbPath;
};

// Lists the asset directories once, before the hooks are installed.
void ScanObjectContent(const std::wstring& gameDirectory);

// The asset of a model ID: the directory named like the model (the model
// info's name hash), whose manifest pins that ID. nullptr for models
// without one.
const ObjectAsset* FindObject(int32_t modelId);

size_t ObjectDirectoryCount();

}  // namespace vfs
