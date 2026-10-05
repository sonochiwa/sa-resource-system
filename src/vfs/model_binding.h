#pragma once

#include "registry/content_scan.h"

#include <cstddef>

namespace vfs {

struct ModelBindingCounts {
    size_t models = 0;
    size_t dictionaries = 0;
    size_t sharedDictionaries = 0;
    size_t paintjobs = 0;
    // Resources bound to a current native file instead of their glb.
    size_t nativeFiles = 0;
};

// Binds the model and texture dictionary of every served asset to its
// current native file, else to its glb, whose loader writes the native
// file. A dictionary other models without content also name is bound all the
// same (counted in sharedDictionaries); vehicle paintjob dictionaries follow
// the glb's variants.
ModelBindingCounts BindServedModels(const registry::Content& content);

}  // namespace vfs
