#pragma once

namespace tests {

// Frame matrices (format.md 5.2): the full node transform where a DFF frame
// would keep it, position and rotation where the engine rebuilds the frame,
// the RW matrix flags, collision shape placement and the baked normals.
void RunFrameTests();

}  // namespace tests
