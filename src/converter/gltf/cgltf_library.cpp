// Compiles the vendored cgltf reader and writer. The project file defines
// CGLTF_IMPLEMENTATION and CGLTF_WRITE_IMPLEMENTATION for this file only and
// holds it to the vendor warning level. cgltf_write.h includes cgltf.h, whose
// implementation has no include guard, so it is the only include.

#include <cgltf_write.h>
