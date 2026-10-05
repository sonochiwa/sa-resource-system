#include "converter/convert/asset_glb.h"

#include "converter/convert/vehicle_converter.h"
#include "converter/file_io.h"
#include "converter/gltf/glb_writer.h"
#include "converter/json_reader.h"

namespace convert {

namespace {

constexpr char kRootEnd[] = "}}";

bool IsRoot(const gltf::Node& node) {
    JsonValue extras;
    std::string error;
    const JsonValue* gtasa = !node.extras.empty() && ParseJson(node.extras, extras, error)
                                 ? extras.Find("gtasa")
                                 : nullptr;
    return gtasa != nullptr && gtasa->StringOr("role", "") == "root";
}

// The members of a JSON object's text without its braces.
bool Members(const std::string& object, std::string& members) {
    const size_t open = object.find('{');
    const size_t close = object.rfind('}');
    if (open == std::string::npos || close == std::string::npos || close < open) {
        return false;
    }
    members = object.substr(open + 1, close - open - 1);
    members.erase(0, members.find_first_not_of(" \n"));
    members.erase(members.find_last_not_of(" \n") + 1);
    return true;
}

}

std::filesystem::path AssetGlbPath(const std::filesystem::path& outDir,
                                   const std::string& assetPath) {
    return outDir / std::filesystem::u8path(kBaseContentDir) /
           std::filesystem::u8path(assetPath + ".glb");
}

std::string UpToContent(const std::string& assetPath) {
    std::string up;
    for (const char c : assetPath) {
        up += c == '/' ? "../" : "";
    }
    return up;
}

bool AddAssetData(gltf::Document& document, const std::string& data, std::string& error) {
    gltf::Node* root = nullptr;
    for (gltf::Node& node : document.nodes) {
        if (IsRoot(node)) {
            if (root != nullptr) {
                error = "more than one node has role root";
                return false;
            }
            root = &node;
        }
    }
    std::string members;
    if (root == nullptr || !Members(data, members)) {
        error = root == nullptr ? "no node has role root" : "the asset data is no JSON object";
        return false;
    }
    // The converter writes root extras compactly: {"gtasa":{...}}.
    std::string& extras = root->extras;
    if (extras.size() < sizeof(kRootEnd) ||
        extras.compare(extras.size() - (sizeof(kRootEnd) - 1), sizeof(kRootEnd) - 1,
                       kRootEnd) != 0) {
        error = "the root node's extras are not {\"gtasa\":{...}}";
        return false;
    }
    if (!members.empty()) {
        extras.insert(extras.size() - (sizeof(kRootEnd) - 1), "," + members);
    }
    return true;
}

bool WriteAssetGlb(const gltf::Document& document, const std::filesystem::path& glb,
                   std::string& error) {
    return MakeDirectories(glb.parent_path(), error) && gltf::WriteGlb(document, glb, error);
}

}
