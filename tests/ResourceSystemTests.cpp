// Unit tests of the parts of Resource System that run without the game: the
// virtual file system (layers, load order, zip mods, whole-asset override,
// the index cache) and the asset registry (layer fallback, model IDs and
// mods\ids.json, the IDE lines fed to the game's loaders). Each test works
// in its own directory under %TEMP%; the exit code is the failure count.

#include "registry_tests.h"
#include "test_support.h"
#include "vfs_tests.h"

#include <cstdio>

int main() {
    tests::RunVfsTests();
    tests::RunRegistryTests();
    tests::RemoveTemporaryDirectories();
    const int failures = tests::FailureCount();
    std::printf(failures == 0 ? "all tests passed\n" : "%d failure(s)\n", failures);
    return failures;
}
