#include "converter/validate/schemas.h"

#include "converter/resource.h"

#include <windows.h>

namespace validate {
namespace {

bool LoadResourceText(int id, std::string& text, std::string& error) {
    HRSRC resource = FindResourceW(nullptr, MAKEINTRESOURCEW(id), RT_RCDATA);
    HGLOBAL loaded = resource ? LoadResource(nullptr, resource) : nullptr;
    const void* bytes = loaded ? LockResource(loaded) : nullptr;
    if (!bytes) {
        error = "embedded schema " + std::to_string(id) + " is missing (error " +
                std::to_string(GetLastError()) + ")";
        return false;
    }
    text.assign(static_cast<const char*>(bytes), SizeofResource(nullptr, resource));
    return true;
}

}  // namespace

bool LoadSchemas(Schemas& schemas, std::string& error) {
    std::string asset;
    std::string extras;
    return LoadResourceText(IDR_ASSET_SCHEMA, asset, error) &&
           LoadResourceText(IDR_EXTRAS_SCHEMA, extras, error) &&
           schemas.asset.Load(asset, error) && schemas.extras.Load(extras, error);
}

}  // namespace validate
