#pragma once

#include "converter/convert/dff_model.h"
#include "converter/convert/transform.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// HAnim hierarchy and skin data of skinned DFFs as the glTF scenes of peds
// and clumps carry them.
namespace convert {

// Flags the loader derives for a node in HAnim order from the index of each
// node's parent node (-1 for none): push when a later node shares its
// parent, pop when no node has it as parent.
uint32_t DerivedNodeFlags(const std::vector<int>& parents, size_t node);

// Notes what the loader rebuilds instead of reading: hierarchy flags and key
// frame size other than 0 and 36, node indices and push/pop flags other than
// the derived ones.
void NoteHierarchy(const SourceModel& model, int hierarchyFrame,
                   const std::vector<int>& nodeFrames, std::vector<std::string>& notes);

// Merges influences that name one bone twice into the first of them; the
// engine sums them anyway, and Blender keeps only one of them. Returns the
// number of vertices changed.
size_t MergeRepeatedBones(formats::Skin& skin);

// The glTF form of a stored RwMatrix: right, up, at and position columns.
Matrix4 StoredMatrix(const std::array<uint32_t, 16>& words);

}
