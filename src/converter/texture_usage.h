#pragma once

#include "converter/asset_inventory.h"
#include "converter/ide_catalog.h"
#include "converter/rw_scan.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

// Resolves every texture name a model's materials reference to one texture in
// the model's TXD or its parents, and measures how textures are shared.
enum class BindingOrigin {
    Ide,
    // A DFF without an IDE entry, paired with the TXD of the same name, which is
    // how the game sets up cutscene special characters and objects.
    SameNameTxd,
    None,
};

struct ModelBinding {
    std::string model;
    std::string txd;
    BindingOrigin origin = BindingOrigin::None;
    const DffRecord* dff = nullptr;
};

enum class UnresolvedReason {
    NoTxd,
    NotInChain,
    NoBinding,
};

struct UnresolvedReference {
    std::string model;
    std::string txd;
    std::string texture;
    TextureRole role = TextureRole::Material;
    UnresolvedReason reason = UnresolvedReason::NotInChain;
};

struct TextureUse {
    const TxdRecord* txd = nullptr;
    const NativeTexture* texture = nullptr;
    uint32_t models = 0;
    // Base level decoded to 8-bit RGBA; mipmaps are not counted.
    uint64_t rgbaBytes = 0;
};

struct SizeTotals {
    uint64_t textures = 0;
    uint64_t rgba = 0;
    uint64_t stored = 0;
};

constexpr size_t kUsageBucketCount = 5;

struct UsageReport {
    std::vector<ModelBinding> bindings;
    size_t ideModels = 0;
    size_t duplicateIdeModels = 0;
    std::vector<std::string> ideModelsWithoutDff;
    size_t shadowedDffs = 0;
    size_t shadowedTxds = 0;
    std::vector<TextureUse> textures;
    std::array<size_t, kUsageBucketCount> distribution{};
    SizeTotals unique;
    SizeTotals embedded;
    SizeTotals unused;
    size_t references = 0;
    size_t resolved = 0;
    std::vector<UnresolvedReference> unresolved;
    std::vector<const TxdRecord*> txdsWithoutModels;
};

UsageReport AnalyzeTextureUsage(const Inventory& inventory, const IdeCatalog& catalog);

const char* UsageBucketLabel(size_t bucket);
const char* UnresolvedReasonText(UnresolvedReason reason);
const char* BindingOriginName(BindingOrigin origin);
