#pragma once

namespace tests {

// The engine meshes the loader builds from glTF primitives: strips and lists
// as stored, primitive order, materialSlots, vertices without welding, and
// the exact axis change of transforms.
void RunMeshTests();

}  // namespace tests
