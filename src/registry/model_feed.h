#pragma once

#include "registry/content_scan.h"

#include <cstddef>
#include <cstdint>
#include <functional>

// Model infos of served assets are built by the game's own IDE line loaders
// from lines generated out of the glbs' data. A vanilla IDE line of a served
// model is replaced in place, so its timing and texture dictionary stay
// vanilla; models no IDE line names (new assets, or vanilla ones whose IDE
// file is gone) are fed when LoadLevel starts its one-time setup, before
// CStreaming::Init2 reads the directories.
namespace registry {

// Hooks the seven per-line loaders and CFileLoader::MatchAllModelStrings;
// all or none. `claim` is called before a new model's line is fed, so its
// model info can be created in plugin memory (limits::ClaimModelInfo); it
// returns false when that is not possible, and the model is skipped.
// `prepared` runs once every model info exists, before the one-time setup.
bool CreateModelFeedHooks(std::function<bool(int32_t)> claim,
                          std::function<void(const Content&)> prepared);

// Lines replaced so far; LoadObjectTypes reports them per IDE file.
size_t ReplacedLineCount();

}  // namespace registry
