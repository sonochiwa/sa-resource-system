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
#include "native/asset_stamps.h"
#include "native/native_file.h"
#include "native/native_store.h"
#include "registry/content_scan.h"
#include "streaming/convert_hook.h"

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

namespace anim {
namespace {

using UncompressedList = const char (*)[32];
using LoadAnimFileFunction = void(__cdecl*)(game::RwStream*, bool, UncompressedList);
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
// A package is read in pieces of this size, so a damaged size field costs no
// more memory than the stream holds.
constexpr size_t kReadPiece = 64u << 10;

LoadAnimFileFunction g_loadAnimFile = nullptr;
LoadObserver g_observer = nullptr;
bool g_serve = false;
// The block name of a package BuildCutscenePackage wrote, which the hook
// loads unchanged once.
std::string g_prebuilt;

uint32_t ReadStream(game::RwStream* stream, void* buffer, uint32_t length) {
    return reinterpret_cast<StreamReadFunction>(game::kRwStreamRead.address)(stream, buffer,
                                                                            length);
}

// Appends the rest of a package of `total` bytes whose start is in `bytes`.
bool ReadRest(game::RwStream* stream, size_t total, std::vector<uint8_t>& bytes) {
    if (total < bytes.size()) {
        core::Log("anim: a package declares %u bytes", static_cast<unsigned>(total));
        return false;
    }
    while (bytes.size() < total) {
        const size_t have = bytes.size();
        const auto wanted = static_cast<uint32_t>(std::min(kReadPiece, total - have));
        bytes.resize(have + wanted);
        const uint32_t read = ReadStream(stream, bytes.data() + have, wanted);
        if (read != wanted) {
            core::Log("anim: a package of %u bytes ends after %u", static_cast<unsigned>(total),
                      static_cast<unsigned>(have + read));
            return false;
        }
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
void LoadPackage(const uint8_t* data, size_t size, bool compressed,
                 UncompressedList uncompressed) {
    game::RwMemory memory = {data, static_cast<uint32_t>(size)};
    game::RwStream* stream = game::RwStreamOpen(game::kStreamMemory, game::kStreamRead, &memory);
    if (!stream) {
        core::Log("anim: cannot open a memory stream");
        return;
    }
    g_loadAnimFile(stream, compressed, uncompressed);
    game::RwStreamClose(stream, &memory);
}

bool BuildPackage(const std::vector<uint8_t>& glb, const std::string& name, bool anpk,
                  std::vector<uint8_t>& package, std::string& error) {
    Library library;
    if (!ReadLibrary(glb.data(), glb.size(), library, error)) {
        return false;
    }
    library.name = name;
    if (library.ignoredChannels > 0) {
        core::Log("anim: %s: %u channels ignored (scale of 1, morph weights)", name.c_str(),
                  static_cast<unsigned>(library.ignoredChannels));
    }
    if (!anpk && !library.floatKeys) {
        for (const std::string& clip : ClipsBeyondCompressedRange(library)) {
            core::Log("anim: %s: %s is beyond the compressed range; kept in floats", name.c_str(),
                      clip.c_str());
        }
    }
    const bool written = WritePackage(library, anpk, package, error);
    if (written) {
        core::Log("anim: %s: %u clips from its library", name.c_str(),
                  static_cast<unsigned>(library.clips.size()));
    }
    return written;
}

const std::wstring& CopyGlb(const registry::Asset& library, size_t copy) {
    return copy == 0 ? library.glbPath : library.lower[copy - 1].glbPath;
}

const std::string& CopyLayer(const registry::Asset& library, size_t copy) {
    return copy == 0 ? library.layerName : library.lower[copy - 1].layerName;
}

// A native package of a copy: the ANP3 or ANPK payload of its native file.
bool LoadNativeCopy(const native::Target& target, std::vector<uint8_t>& package) {
    std::vector<uint8_t> file;
    native::FileView view;
    if (!native::Load(target.name, target.stamp, file) ||
        !native::ReadNativeFile(file.data(), file.size(), view) ||
        view.kind != native::Kind::kAnimationPackage) {
        return false;
    }
    package.assign(view.payload, view.payload + view.payloadSize);
    return true;
}

// The package of a library from its copies, from `first` down: the current
// copy is 0, the lower layers' copies follow, highest first (format.md 2.2).
// A copy reads its native file, or builds from its glb and writes one under its
// own name; a copy that fails is marked so that later starts skip it. With a
// streaming ID the copies are that block's native targets.
bool BuildFromCopies(const registry::Asset& library, const std::string& name, bool anpk,
                     size_t first, int32_t streamingId, std::vector<uint8_t>& package) {
    const registry::Content* content = registry::ActiveContent();
    const std::vector<native::Target> targets =
        content ? native::AssetTargets(*content, library, anpk ? "anpk" : "anp3", false)
                : std::vector<native::Target>();
    for (size_t copy = first; copy <= library.lower.size(); ++copy) {
        const native::Target* target = copy < targets.size() ? &targets[copy] : nullptr;
        package.clear();
        if (target && native::Failed(*target)) {
            // The block's native target moves past the skipped copy as well.
            if (streamingId >= 0) {
                native::FailTarget(streamingId);
            }
            continue;
        }
        if (target && LoadNativeCopy(*target, package)) {
            return true;
        }
        std::vector<uint8_t> glb;
        std::string error = "cannot read the glb";
        if (core::ReadWholeFile(CopyGlb(library, copy), glb) &&
            BuildPackage(glb, name, anpk, package, error)) {
            if (copy > 0) {
                core::Log("anim: %s: using the copy of layer %s", library.path.c_str(),
                          CopyLayer(library, copy).c_str());
            }
            std::vector<uint8_t> file =
                native::WriteNativeFile(native::Kind::kAnimationPackage, {}, package);
            if (streamingId >= 0) {
                native::SaveTarget(streamingId, std::move(file));
            } else if (target) {
                native::Save(target->name, target->stamp, std::move(file));
            }
            return true;
        }
        core::Log("anim: %s (%s): %s", library.path.c_str(), CopyLayer(library, copy).c_str(),
                  error.c_str());
        if (streamingId >= 0) {
            native::FailTarget(streamingId);
        } else if (target) {
            native::MarkFailed(*target);
        }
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
    const int32_t streamingId = streaming::ConvertingId();
    const bool inRange =
        streamingId >= game::kIfpBase && streamingId < game::kIfpBase + game::kAnimBlockCount;
    const BoundBlock* block = inRange ? FindBoundBlock(streamingId - game::kIfpBase) : nullptr;
    if (!block) {
        core::Log("anim: a glb reached the IFP loader outside a bound block; ignored");
        return;
    }
    std::vector<uint8_t> package;
    std::string error;
    if (ReadRest(stream, length, glb) &&
        BuildPackage(glb, block->name, false, package, error)) {
        LoadPackage(package.data(), package.size(), compressed, uncompressed);
        Notify(block->name);
        native::SaveTarget(streamingId,
                           native::WriteNativeFile(native::Kind::kAnimationPackage, {}, package));
        return;
    }
    core::Log("anim: %s: %s", block->name.c_str(),
              error.empty() ? "the glb is incomplete" : error.c_str());
    native::FailTarget(streamingId);
    const registry::Asset* library = FindServedLibrary(block->name.c_str());
    if (library &&
        BuildFromCopies(*library, block->name, false, block->copy + 1, streamingId, package)) {
        LoadPackage(package.data(), package.size(), compressed, uncompressed);
        Notify(block->name);
        return;
    }
    core::Log("anim: ERROR: %s: no layer's library builds; the block stays empty",
              block->name.c_str());
}

// A streamed block bound to its native package: the game's loader reads it
// from the stream as it would an IFP.
bool LoadNative(game::RwStream* stream, bool compressed, UncompressedList uncompressed) {
    const uint8_t* data = nullptr;
    size_t size = 0;
    native::FileView view;
    if (!game::MemoryStreamBytes(stream, data, size) || !native::ReadNativeFile(data, size, view) ||
        view.kind != native::Kind::kAnimationPackage) {
        return false;
    }
    game::RwStreamSkip(stream, static_cast<uint32_t>(view.payloadOffset));
    g_loadAnimFile(stream, compressed, uncompressed);
    const int32_t index = streaming::ConvertingId() - game::kIfpBase;
    const BoundBlock* block = FindBoundBlock(index);
    if (block) {
        Notify(block->name);
    }
    return true;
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
        LoadPackage(ifp.data(), ifp.size(), compressed, uncompressed);
        Notify(name);
        return;
    }
    const registry::Asset* library = g_serve ? FindServedLibrary(name.c_str()) : nullptr;
    if (library) {
        const bool anpk = std::memcmp(ifp.data(), "ANPK", 4) == 0;
        std::vector<uint8_t> package;
        if (!BuildFromCopies(*library, name, anpk, 0, -1, package)) {
            // As for a streamed block (LoadGlb), the block exists without
            // clips; the IFP data the game read is not used either.
            core::Log("anim: ERROR: %s: no layer's library builds; the block stays empty",
                      library->path.c_str());
            Library empty;
            empty.name = name;
            std::string error;
            WriteAnp3(empty, package, error);
        }
        LoadPackage(package.data(), package.size(), compressed, uncompressed);
        Notify(name);
        return;
    }
    LoadPackage(ifp.data(), ifp.size(), compressed, uncompressed);
    Notify(name);
}

void __cdecl LoadAnimFileHook(game::RwStream* stream, bool compressed,
                              UncompressedList uncompressed) {
    if (LoadNative(stream, compressed, uncompressed)) {
        return;
    }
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
    if (serve && !streaming::CreateConvertHook()) {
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

std::vector<uint8_t> BuildNativeBlock(int32_t index) {
    const BoundBlock* block = FindBoundBlock(index);
    std::vector<uint8_t> glb;
    std::vector<uint8_t> package;
    std::string error;
    if (!block || !core::ReadWholeFile(block->glbPath, glb) ||
        !BuildPackage(glb, block->name, false, package, error)) {
        return {};
    }
    return native::WriteNativeFile(native::Kind::kAnimationPackage, {}, package);
}

void SetLoadObserver(LoadObserver observer) {
    g_observer = observer;
}

bool BuildCutscenePackage(const char* name, std::vector<uint8_t>& package) {
    const registry::Asset* library = g_serve ? FindServedLibrary(name) : nullptr;
    if (!library || !BuildFromCopies(*library, library->modelName, true, 0, -1, package)) {
        return false;
    }
    g_prebuilt = library->modelName;
    return true;
}

}  // namespace anim
