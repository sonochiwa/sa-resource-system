#pragma once

#include "converter/gltf/gltf_document.h"

#include <filesystem>
#include <string>

// The output of an asset (format.md 3, 4): one glb at <content>/<asset
// path>.glb whose root node carries the asset's data in its extras.gtasa.
namespace convert {

// <outDir>/content/<asset path>.glb
std::filesystem::path AssetGlbPath(const std::filesystem::path& outDir,
                                   const std::string& assetPath);

// The way from an asset's glb up to content, for the uris of shared
// textures: "../" for every folder the glb lies in.
std::string UpToContent(const std::string& assetPath);

// Adds the members of the asset data (a JSON object) to the extras.gtasa of
// the document's root node, after its node keys. Fails without exactly one
// root node.
bool AddAssetData(gltf::Document& document, const std::string& data, std::string& error);

// Writes the document to the glb path, creating its folder.
bool WriteAssetGlb(const gltf::Document& document, const std::filesystem::path& glb,
                   std::string& error);

}
