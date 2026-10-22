// Unit tests of the parts of Resource System that run without the game: the
// virtual file system (layers, load order, zip mods, whole-asset override,
// the index cache), the asset registry (the data on a glb's root node, layer
// fallback, model IDs and mods\ids.json, the IDE lines fed to the game's
// loaders, the handling plan), the animation
// packages written from library glbs, the ped hierarchy derived from a joint
// tree, the clothes keys and the clothing glb plan, ResourceConverter validate
// with its JSON Schema subset, the PBR data path (material description,
// tangents, the normal map swizzle), the COL entries of the collision cache,
// the glb extras the model loaders read, the engine meshes of glTF
// primitives, the 2dfx entries from the converter's extras through the
// object loader, the clump records of native models, the build identity that
// owns the cache, the swap of another build's cache, the one file per name
// of the native store, the frame matrices,
// frame rule, frame names and collision shapes of every model type, the
// verifier's model of the vehicle frames the engine keeps, the
// legacy files the file audit looks for, the level files convert-data
// rewrites, the upgrade parts the converter's model catalog takes from
// carmods.dat, the folders that may hold texture sets and the DDS a PNG
// carries, and the texture rules (sRGB curve, mip levels, encoder output,
// texture names). Each test works in its own directory under %TEMP%; the
// exit code is the failure count.

#include "anim_tests.h"
#include "audit_tests.h"
#include "clothes_tests.h"
#include "collision_tests.h"
#include "native_tests.h"
#include "data_tests.h"
#include "effect_tests.h"
#include "engine_tests.h"
#include "frame_rule_tests.h"
#include "frame_tests.h"
#include "file_io_tests.h"
#include "handling_tests.h"
#include "hook_tests.h"
#include "level_path_tests.h"
#include "mesh_tests.h"
#include "model_tests.h"
#include "ped_tests.h"
#include "record_tests.h"
#include "registry_tests.h"
#include "render_tests.h"
#include "test_messages_tests.h"
#include "test_support.h"
#include "texture_rule_tests.h"
#include "texture_tests.h"
#include "ui_tests.h"
#include "uv_animation_tests.h"
#include "upgrade_tests.h"
#include "validate_model_tests.h"
#include "validate_tests.h"
#include "vfs_tests.h"

#include <cstdio>
#include <cwchar>

int wmain(int argc, wchar_t** argv) {
    if (argc == 3 && std::wcscmp(argv[1], L"--atomic-write-fixture") == 0) {
        return tests::RunAtomicWriteFixture(argv[2]);
    }
    tests::RunHookTests();
    tests::RunFileIoTests();
    tests::RunVfsTests();
    tests::RunLevelPathTests();
    tests::RunRegistryTests();
    tests::RunHandlingTests();
    tests::RunUpgradeTests();
    tests::RunAnimationTests();
    tests::RunUvAnimationTests();
    tests::RunRenderTests();
    tests::RunClothesTests();
    tests::RunPedTests();
    tests::RunRecordTests();
    tests::RunSchemaTests();
    tests::RunValidateTests();
    tests::RunValidateModelTests();
    tests::RunCollisionTests();
    tests::RunNativeTests();
    tests::RunModelTests();
    tests::RunMeshTests();
    tests::RunFrameTests();
    tests::RunEngineTests();
    tests::RunEffectTests();
    tests::RunFrameRuleTests();
    tests::RunAuditTests();
    tests::RunDataTests();
    tests::RunTextureSetTests();
    tests::RunTextureTests();
    tests::RunTextureRuleTests();
    tests::RunTestMessageTests();
    tests::RemoveTemporaryDirectories();
    const int failures = tests::FailureCount();
    std::printf(failures == 0 ? "all tests passed\n" : "%d failure(s)\n", failures);
    return failures;
}
