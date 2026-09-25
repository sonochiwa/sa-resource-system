#pragma once

#include <filesystem>
#include <map>
#include <string>
#include <vector>

// Model definitions and texture dictionary parents from the item definition
// files the game loads through data\default.dat and data\gta.dat.
struct IdeModel {
    std::string model;
    std::string txd;
};

struct IdeCatalog {
    std::vector<std::string> files;
    std::vector<std::string> missingFiles;
    std::vector<IdeModel> models;
    // Lower-case child TXD name to parent TXD name; later definitions win, as in the game.
    std::map<std::string, std::string> txdParents;
    size_t explicitParents = 0;
    size_t vehicleParents = 0;
    std::map<std::string, size_t> modelsBySection;
};

bool LoadIdeCatalog(const std::filesystem::path& gameDir, IdeCatalog& catalog, std::string& error);
