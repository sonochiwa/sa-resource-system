#include "anim/load_hook.h"

#include "anim/anim_blocks.h"
#include "anim/anp3_writer.h"
#include "anim/anpk_writer.h"
#include "anim/library.h"
#include "core/file.h"
#include "core/log.h"
#include "core/pattern_hook.h"
#include "game/anim_addresses.h"
#include "game/loader_addresses.h"
#include "game/rw_api.h"
#include "game/rw_types.h"
#include "registry/content_scan.h"

#include <algorithm>
#include <cfloat>
#include <cstring>
#include <string>
#include <vector>

namespace anim {
namespace {

using UncompressedList = const char (*)[32];
using LoadAnimFileFunction = void(__cdecl*)(game::RwStream*, bool, UncompressedList);
using ConvertBufferFunction = bool(__cdecl*)(uint8_t*, int32_t);
using StreamReadFunction = uint32_t(__cdecl*)(game::RwStream*, void*, uint32_t);

// Package header: four-character format and the size of the rest. A glb
// starts with "glTF", its version and its total length.
constexpr size_t kHeaderSize = 8;
constexpr size_t kGlbHeaderSize = 12;
// Block name: 24 bytes after the ANP3 header; in ANPK, after the package
// header, the INFO header and the clip count.
constexpr size_t kAnp3NameOffset = 8;
constexpr size_t kAnp3NameSize = 24;
constexpr size_t kAnpkNameOffset = 20;
// The largest package the loader accepts, far above any vanilla IFP.
constexpr uint32_t kMaxPackageSize = 64u << 20;

LoadAnimFileFunction g_loadAnimFile = nullptr;
ConvertBufferFunction g_convertBuffer = nullptr;
LoadObserver g_observer = nullptr;
bool g_serve = false;
// The block name of a package BuildCutscenePackage wrote, which the hook
// loads unchanged once.
std::string g_prebuilt;
// The resource CStreaming::ConvertBufferToObject is converting, or -1.
int32_t g_streamingId = -1;

uint32_t ReadStream(game::RwStream* stream, void* buffer, uint32_t length) {
    return reinterpret_cast<StreamReadFunction>(game::kRwStreamRead.address)(stream, buffer,
                                                                            length);
}

// Appends the rest of a package of `total` bytes whose start is in `bytes`.
bool ReadRest(game::RwStream* stream, size_t total, std::vector<uint8_t>& bytes) {
    const size_t have = bytes.size();
    if (total < have || total > kMaxPackageSize) {
        core::Log("anim: a package declares %u bytes", static_cast<unsigned>(total));
        return false;
    }
    bytes.resize(total);
    const uint32_t wanted = static_cast<uint32_t>(total - have);
    const uint32_t read = wanted > 0 ? ReadStream(stream, bytes.data() + have, wanted) : 0;
    if (read != wanted) {
        core::Log("anim: a package of %u bytes ends after %u", static_cast<unsigned>(total),
                  static_cast<unsigned>(have + read));
        return false;
    }
    return true;
}

std::string PackageName(const std::vector<uint8_t>& ifp) {
    const bool anpk = std::memcmp(ifp.data(), "ANPK", 4) == 0;
    const size_t offset = anpk ? kAnpkNameOffset : kAnp3NameOffset;
    if (ifp.size() <= offset) {
        return {};
    }
    const size_t rest = ifp.size() - offset;
    const size_t limit = anpk ? rest : std::min(kAnp3NameSize, rest);
    const char* name = reinterpret_cast<const char*>(ifp.data() + offset);
    return std::string(name, strnlen(name, limit));
}

// Runs the game's loader over a package in memory.
void LoadPackage(const std::vector<uint8_t>& package, bool compressed,
                 UncompressedList uncompressed) {
    game::RwMemory memory = {package.data(), static_cast<uint32_t>(package.size())};
    game::RwStream* stream = game::RwStreamOpen(game::kStreamMemory, game::kStreamRead, &memory);
    if (!stream) {
        core::Log("anim: cannot open a memory stream");
        return;
    }
    g_loadAnimFile(stream, compressed, uncompressed);
    game::RwStreamClose(stream, &memory);
}

// Direct3D leaves the x87 unit at 24-bit precision, under which the CRT's
// double math (sqrt, rounding) gives other results than in the converter;
// undoing the converter's normalisation needs them to agree bit for bit.
class DoublePrecision {
public:
    DoublePrecision() {
        _controlfp_s(&saved_, 0, 0);
        unsigned int unused = 0;
        _controlfp_s(&unused, _PC_53 | _RC_NEAR, _MCW_PC | _MCW_RC);
    }
    ~DoublePrecision() {
        unsigned int unused = 0;
        _controlfp_s(&unused, saved_, _MCW_PC | _MCW_RC);
    }
    DoublePrecision(const DoublePrecision&) = delete;
    DoublePrecision& operator=(const DoublePrecision&) = delete;

private:
    unsigned int saved_ = 0;
};

bool BuildPackage(const std::vector<uint8_t>& glb, const std::string& name, bool anpk,
                  std::vector<uint8_t>& package, std::string& error) {
    const DoublePrecision precision;
    Library library;
    if (!ReadLibrary(glb.data(), glb.size(), library, error)) {
        return false;
    }
    library.name = name;
    if (library.ignoredChannels > 0) {
        core::Log("anim: %s: %u scale or weight channels ignored", name.c_str(),
                  static_cast<unsigned>(library.ignoredChannels));
    }
    const bool written =
        anpk ? WriteAnpk(library, package, error) : WriteAnp3(library, package, error);
    if (written) {
        core::Log("anim: %s: %u clips from its library", name.c_str(),
                  static_cast<unsigned>(library.clips.size()));
    }
    return written;
}

// A library whose glb cannot be built tries the lower layers' copies of its
// asset, highest first, before the IFP (format.md 2.3).
bool BuildFromLowerLayers(const registry::Asset* library, const std::string& name, bool anpk,
                          std::vector<uint8_t>& package) {
    for (size_t i = 0; library && i < library->lower.size(); ++i) {
        const registry::LowerSource& source = library->lower[i];
        std::vector<uint8_t> glb;
        std::string error = "cannot read the glb";
        package.clear();
        if (core::ReadWholeFile(source.glbPath, glb) &&
            BuildPackage(glb, name, anpk, package, error)) {
            core::Log("anim: %s: using the copy of layer %s", library->path.c_str(),
                      source.layerName.c_str());
            return true;
        }
        core::Log("anim: %s (%s): %s", library->path.c_str(), source.layerName.c_str(),
                  error.c_str());
    }
    package.clear();
    return false;
}

void Notify(const std::string& name) {
    if (g_observer) {
        g_observer(name.c_str());
    }
}

// A streamed block bound to a library: its glb is in the stream.
void LoadGlb(game::RwStream* stream, std::vector<uint8_t>& glb, bool compressed,
             UncompressedList uncompressed) {
    uint32_t length = 0;
    if (ReadStream(stream, &length, sizeof(length)) != sizeof(length)) {
        core::Log("anim: a glb package ends in its header");
        return;
    }
    glb.insert(glb.end(), reinterpret_cast<const uint8_t*>(&length),
               reinterpret_cast<const uint8_t*>(&length) + sizeof(length));
    const bool inRange = g_streamingId >= game::kIfpBase &&
                         g_streamingId < game::kIfpBase + game::kAnimBlockCount;
    const BoundBlock* block = inRange ? FindBoundBlock(g_streamingId - game::kIfpBase) : nullptr;
    if (!block) {
        core::Log("anim: a glb reached the IFP loader outside a bound block; ignored");
        return;
    }
    std::vector<uint8_t> package;
    std::string error;
    if (ReadRest(stream, length, glb) &&
        BuildPackage(glb, block->name, false, package, error)) {
        LoadPackage(package, compressed, uncompressed);
        Notify(block->name);
        return;
    }
    core::Log("anim: %s: %s", block->name.c_str(),
              error.empty() ? "the glb is incomplete" : error.c_str());
    if (BuildFromLowerLayers(FindServedLibrary(block->name.c_str()), block->name, false,
                             package)) {
        LoadPackage(package, compressed, uncompressed);
        Notify(block->name);
        return;
    }
    core::Log("anim: %s: loading the IFP", block->name.c_str());
    if (!ReadArchivedIfp(*block, package)) {
        core::Log("anim: %s: no IFP to fall back to; the block stays empty", block->name.c_str());
        return;
    }
    LoadPackage(package, compressed, uncompressed);
    Notify(block->name);
}

// IFP data: ped.ifp at start-up, a cutscene, or a block no library serves.
// A served library of the same block name replaces it.
void LoadIfp(game::RwStream* stream, std::vector<uint8_t>& ifp, bool compressed,
             UncompressedList uncompressed) {
    uint32_t size = 0;
    std::memcpy(&size, ifp.data() + 4, sizeof(size));
    if (!ReadRest(stream, kHeaderSize + static_cast<size_t>(size), ifp)) {
        return;
    }
    const std::string name = PackageName(ifp);
    if (!g_prebuilt.empty() && _stricmp(g_prebuilt.c_str(), name.c_str()) == 0) {
        g_prebuilt.clear();
        LoadPackage(ifp, compressed, uncompressed);
        Notify(name);
        return;
    }
    const registry::Asset* library = g_serve ? FindServedLibrary(name.c_str()) : nullptr;
    if (library) {
        const bool anpk = std::memcmp(ifp.data(), "ANPK", 4) == 0;
        std::vector<uint8_t> glb;
        std::vector<uint8_t> package;
        std::string error = "cannot read the glb";
        if (core::ReadWholeFile(library->glbPath, glb) &&
            BuildPackage(glb, name, anpk, package, error)) {
            LoadPackage(package, compressed, uncompressed);
            Notify(name);
            return;
        }
        core::Log("anim: %s: %s", library->path.c_str(), error.c_str());
        if (BuildFromLowerLayers(library, name, anpk, package)) {
            LoadPackage(package, compressed, uncompressed);
            Notify(name);
            return;
        }
        core::Log("anim: %s: loading the IFP", library->path.c_str());
    }
    LoadPackage(ifp, compressed, uncompressed);
    Notify(name);
}

void __cdecl LoadAnimFileHook(game::RwStream* stream, bool compressed,
                              UncompressedList uncompressed) {
    std::vector<uint8_t> header(kHeaderSize);
    if (ReadStream(stream, header.data(), kHeaderSize) != kHeaderSize) {
        core::Log("anim: an animation package ends in its header");
        return;
    }
    if (std::memcmp(header.data(), "glTF", 4) == 0) {
        LoadGlb(stream, header, compressed, uncompressed);
    } else {
        LoadIfp(stream, header, compressed, uncompressed);
    }
}

bool __cdecl ConvertBufferToObjectHook(uint8_t* buffer, int32_t streamingId) {
    const int32_t previous = g_streamingId;
    g_streamingId = streamingId;
    const bool converted = g_convertBuffer(buffer, streamingId);
    g_streamingId = previous;
    return converted;
}

}  // namespace

bool CreateAnimationHooks(bool serve) {
    if (!core::VerifyPattern(game::kRwStreamRead) ||
        (serve && !core::VerifyPattern(game::kRegisterAnimBlock))) {
        core::Log("anim: hooks not installed");
        return false;
    }
    if (!core::CreatePatternHook(game::kLoadAnimFile, reinterpret_cast<void*>(&LoadAnimFileHook),
                                 reinterpret_cast<void**>(&g_loadAnimFile))) {
        core::Log("anim: hooks not installed");
        return false;
    }
    if (serve && !core::CreatePatternHook(game::kConvertBufferToObject,
                                          reinterpret_cast<void*>(&ConvertBufferToObjectHook),
                                          reinterpret_cast<void**>(&g_convertBuffer))) {
        core::RemovePatternHook(game::kLoadAnimFile);
        core::Log("anim: hooks not installed");
        return false;
    }
    g_serve = serve;
    if (serve) {
        registry::SetServed(registry::AssetType::kAnimationLibrary);
    }
    return true;
}

void SetLoadObserver(LoadObserver observer) {
    g_observer = observer;
}

bool BuildCutscenePackage(const char* name, std::vector<uint8_t>& package) {
    const registry::Asset* library = g_serve ? FindServedLibrary(name) : nullptr;
    std::vector<uint8_t> glb;
    std::string error = "cannot read the glb";
    if (!library) {
        return false;
    }
    if (!core::ReadWholeFile(library->glbPath, glb) ||
        !BuildPackage(glb, library->modelName, true, package, error)) {
        core::Log("anim: %s: %s", library->path.c_str(), error.c_str());
        return false;
    }
    g_prebuilt = library->modelName;
    return true;
}

}  // namespace anim
