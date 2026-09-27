#pragma once

#include "registry/content_scan.h"

#include <cstddef>

namespace vfs {

struct ModelBindingCounts {
    size_t models = 0;
    size_t dictionaries = 0;
    size_t sharedDictionaries = 0;
    size_t paintjobs = 0;
    // Resources bound to a current cooked file instead of their glb.
    size_t cooked = 0;
};

// Binds the model and texture dictionary of every served asset to its glb.
// A dictionary is bound only when every model using it is served; vehicle
// paintjob dictionaries follow the glb's variants.
ModelBindingCounts BindServedModels(const registry::Content& content);

}  // namespace vfs
