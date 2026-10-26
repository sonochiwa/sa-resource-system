#pragma once

#include "vfs/layers.h"

#include <cstdint>
#include <string>
#include <vector>

// What `validate <path>` checks: the path decides between a whole mods
// directory, one mod (folder or zip), one asset (its glb, or a texture
// folder) and a glb outside the category folders.
// The layers put the checked content above the base content, so texture
// uris, model names, IDs and basedOn resolve as in the game.
namespace validate {

struct InputOptions {
    std::wstring path;
    // --game: a game directory with content (and mods\ids.json).
    std::wstring gameDirectory;
    // --base: the base content directory itself.
    std::wstring baseDirectory;
};

struct ValidationInput {
    // Lowest first; the base content, when found, is layer 0.
    std::vector<vfs::Layer> layers;
    // The layers whose assets are checked; the others are context.
    std::vector<uint32_t> targets;
    bool hasBase = false;
    // A game/mods folder or that game's base content: require startup files.
    bool completeGame = false;
    // One asset: only this asset path is checked.
    std::string assetPath;
    // A glb outside the category folders: checked on its own.
    std::wstring looseGlb;
    // Its logical path when the folder layout gives one, else empty.
    std::string looseGlbPath;
    // mods\ids.json of the game, when the game directory is known.
    std::wstring idsFile;
    // What the input is, for the report header.
    std::string description;
    // Load order and extraction notes, "error: ..." or "warning: ...".
    std::vector<std::string> notes;
    // Scratch directory for zip extraction, removed by ReleaseInput.
    std::wstring scratch;

    bool IsTarget(uint32_t layer) const;
};

bool ResolveInput(const InputOptions& options, ValidationInput& input, std::string& error);
void ReleaseInput(ValidationInput& input);

}  // namespace validate
