#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

// The reload pass of a model list, after the first pass has dumped every
// model: it logs "autotest: reload pass", deletes the RW objects of the world
// (CStreaming::DeleteAllRwObjects), evicts every listed model and its
// dictionaries. Marker templates are shut down and restored through the
// game's own functions when their models are in the list. It then loads
// each again. A model nothing in the world uses is
// dumped at once and released; one the world used is requested again and
// dumped after kResidentFrames game frames, when the world has rebuilt and
// rendered its instances, then handed back to the streaming. A model that
// stays referenced is logged as not reloaded. The dumps after the marker
// compare with the first pass's.
namespace autotest {

void StartReloadPass(const std::vector<int32_t>& models,
                     const std::map<int32_t, std::string>& slotNames);

// Runs once per game frame after StartReloadPass; true once the pass is over.
bool RunReloadPassFrame();

}  // namespace autotest
