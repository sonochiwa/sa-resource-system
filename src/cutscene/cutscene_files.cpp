#include "cutscene/cutscene_files.h"

#include "anim/load_hook.h"
#include "core/call_redirect.h"
#include "core/file.h"
#include "core/log.h"
#include "core/module.h"
#include "game/cutscene_addresses.h"
#include "game/loader_addresses.h"
#include "game/rw_api.h"
#include "registry/content_scan.h"
#include "vfs/logical_path.h"

#include <windows.h>

#include <algorithm>
#include <cstring>
#include <vector>

namespace cutscene {
namespace {

using ReadDirFunction = void(__thiscall*)(void*, const char*);
using FindFunction = bool(__thiscall*)(void*, const char*, uint32_t*, uint32_t*);
using StreamOpenFunction = game::RwStream*(__cdecl*)(int32_t, int32_t, const void*);
using StreamCloseFunction = int32_t(__cdecl*)(game::RwStream*, void*);
using FileOpenFunction = void*(__cdecl*)(const char*, const char*);
using FileCloseFunction = int32_t(__cdecl*)(void*);

constexpr char kArchive[] = "ANIM\\CUTS.IMG";
constexpr char kDataDirectory[] = "cutscene";

enum Kind : size_t { kCut, kIfp, kDat, kKindCount };
constexpr const char* kExtensions[kKindCount] = {"cut", "ifp", "dat"};

// A file of the cutscene being loaded, from the content: bytes for the
// RenderWare stream reads (.cut, .ifp), a path for the CFileMgr read (.dat).
struct Served {
    bool fromContent = false;
    std::vector<uint8_t> bytes;
    std::string path;
    uint32_t sectors = 0;
    game::RwMemory memory = {};
    game::RwStream* stream = nullptr;
};

Served g_served[kKindCount];
FileSources g_sources;

ReadDirFunction g_readDir[2] = {};
FindFunction g_findCut = nullptr;
FindFunction g_findIfp = nullptr;
FindFunction g_findDat = nullptr;
StreamOpenFunction g_openCut = nullptr;
StreamOpenFunction g_openIfp = nullptr;
StreamCloseFunction g_closeCut = nullptr;
StreamCloseFunction g_closeIfp = nullptr;
FileOpenFunction g_openDat = nullptr;
FileCloseFunction g_closeDat = nullptr;
// The archive's directory was read into the cutscene directory since the
// last Clear (only when the content lacks a file).
bool g_archiveRead = false;

std::string CutsceneName() {
    const char* name = reinterpret_cast<const char*>(game::kCutsceneName);
    return std::string(name, strnlen(name, game::kCutsceneNameSize));
}

uint32_t Sectors(size_t bytes) {
    return static_cast<uint32_t>(std::max<size_t>(1, (bytes + game::kSectorSize - 1) /
                                                         game::kSectorSize));
}

const vfs::FileEntry* ContentFile(const std::string& name, Kind kind) {
    const registry::Content* content = registry::ActiveContent();
    if (!content) {
        return nullptr;
    }
    const std::string key = vfs::PathKey(name);
    return content->files.Find(std::string(kDataDirectory) + "/" + key + "/" + key + "." +
                               kExtensions[kind]);
}

bool ContentHasCutscenes() {
    const registry::Content* content = registry::ActiveContent();
    return content && !content->files.LooseFilesUnder(kDataDirectory).empty();
}

std::string& SourceOf(Kind kind) {
    return kind == kCut ? g_sources.cut : kind == kIfp ? g_sources.ifp : g_sources.dat;
}

// Looks the file up in the content and keeps what the game's read needs:
// the .cut padded with zeros to whole sectors, as the game reads whole
// sectors into a buffer of that size and parses up to the first zero byte.
void Prepare(Kind kind) {
    Served& served = g_served[kind];
    served = Served{};
    const std::string name = CutsceneName();
    if (kind == kIfp) {
        served.fromContent = anim::BuildCutscenePackage(name.c_str(), served.bytes);
    } else if (const vfs::FileEntry* file = ContentFile(name, kind)) {
        served.path = core::Narrow(file->physical);
        served.fromContent = kind == kDat || core::ReadWholeFile(file->physical, served.bytes);
        served.sectors = Sectors(static_cast<size_t>(file->size) + 1);
    }
    if (kind != kDat) {
        served.sectors = Sectors(served.bytes.size() + (kind == kCut ? 1 : 0));
        served.bytes.resize(kind == kCut ? static_cast<size_t>(served.sectors) * game::kSectorSize
                                         : served.bytes.size());
    }
    SourceOf(kind) = served.fromContent ? "content" : "cuts.img";
    if (served.fromContent) {
        core::Log("cutscene %s: %s from the content", name.c_str(), kExtensions[kind]);
    } else {
        core::Log("cutscene %s: no %s in the content; reading %s", name.c_str(),
                  kExtensions[kind], kArchive);
    }
}

// The fallback reads anim\cuts.img, whose directory is then needed.
void ReadArchiveDirectory(void* directory) {
    if (g_archiveRead) {
        return;
    }
    g_archiveRead = true;
    if (GetFileAttributesA(kArchive) == INVALID_FILE_ATTRIBUTES) {
        core::Log("cutscene: %s is missing", kArchive);
        return;
    }
    g_readDir[0](directory, kArchive);
}

bool Answer(Kind kind, FindFunction original, void* directory, const char* name,
            uint32_t* offset, uint32_t* size) {
    const Served& served = g_served[kind];
    if (served.fromContent) {
        *offset = 0;
        *size = served.sectors;
        return true;
    }
    ReadArchiveDirectory(directory);
    const bool found = original(directory, name, offset, size);
    SourceOf(kind) = found ? "cuts.img" : "none";
    return found;
}

game::RwStream* OpenMemory(Kind kind) {
    Served& served = g_served[kind];
    served.memory = {served.bytes.data(), static_cast<uint32_t>(served.bytes.size())};
    served.stream = game::RwStreamOpen(game::kStreamMemory, game::kStreamRead, &served.memory);
    return served.stream;
}

int32_t CloseStream(Kind kind, StreamCloseFunction original, game::RwStream* stream,
                    void* data) {
    Served& served = g_served[kind];
    if (!stream) {
        return 0;
    }
    if (stream != served.stream) {
        return original(stream, data);
    }
    const int32_t closed = game::RwStreamClose(stream, &served.memory);
    served = Served{};
    return closed;
}

// CDirectory::ReadDirFile("ANIM\\CUTS.IMG"): with cutscenes in the content
// the directory stays empty; a file the content lacks reads it on demand.
template <size_t Site>
void __fastcall ReadDirHook(void* directory, void*, const char* path) {
    g_archiveRead = false;
    if (ContentHasCutscenes()) {
        return;
    }
    g_archiveRead = true;
    g_readDir[Site](directory, path);
}

bool __fastcall FindCutHook(void* directory, void*, const char* name, uint32_t* offset,
                            uint32_t* size) {
    Prepare(kCut);
    return Answer(kCut, g_findCut, directory, name, offset, size);
}

game::RwStream* __cdecl OpenCutHook(int32_t type, int32_t access, const void* data) {
    return g_served[kCut].fromContent ? OpenMemory(kCut) : g_openCut(type, access, data);
}

int32_t __cdecl CloseCutHook(game::RwStream* stream, void* data) {
    return CloseStream(kCut, g_closeCut, stream, data);
}

game::RwStream* __cdecl OpenIfpHook(int32_t type, int32_t access, const void* data) {
    Prepare(kIfp);
    return g_served[kIfp].fromContent ? OpenMemory(kIfp) : g_openIfp(type, access, data);
}

bool __fastcall FindIfpHook(void* directory, void*, const char* name, uint32_t* offset,
                            uint32_t* size) {
    return Answer(kIfp, g_findIfp, directory, name, offset, size);
}

int32_t __cdecl CloseIfpHook(game::RwStream* stream, void* data) {
    return CloseStream(kIfp, g_closeIfp, stream, data);
}

void* __cdecl OpenDatHook(const char* path, const char* mode) {
    Prepare(kDat);
    Served& served = g_served[kDat];
    if (served.fromContent) {
        void* file = g_openDat(served.path.c_str(), mode);
        if (file) {
            return file;
        }
        core::Log("cutscene: cannot open %s; reading %s", served.path.c_str(), kArchive);
        served.fromContent = false;
    }
    return g_openDat(path, mode);
}

bool __fastcall FindDatHook(void* directory, void*, const char* name, uint32_t* offset,
                            uint32_t* size) {
    return Answer(kDat, g_findDat, directory, name, offset, size);
}

int32_t __cdecl CloseDatHook(void* file) {
    return file ? g_closeDat(file) : 0;
}

struct Redirect {
    const core::CodeSite& site;
    void* replacement;
    void** previous;
};

}  // namespace

bool CreateCutsceneFileHooks() {
    const Redirect redirects[] = {
        {game::kLoadDataReadDirCall, reinterpret_cast<void*>(&ReadDirHook<0>),
         reinterpret_cast<void**>(&g_readDir[0])},
        {game::kOverlayReadDirCall, reinterpret_cast<void*>(&ReadDirHook<1>),
         reinterpret_cast<void**>(&g_readDir[1])},
        {game::kCutFindCall, reinterpret_cast<void*>(&FindCutHook),
         reinterpret_cast<void**>(&g_findCut)},
        {game::kCutOpenCall, reinterpret_cast<void*>(&OpenCutHook),
         reinterpret_cast<void**>(&g_openCut)},
        {game::kCutCloseCall, reinterpret_cast<void*>(&CloseCutHook),
         reinterpret_cast<void**>(&g_closeCut)},
        {game::kIfpOpenCall, reinterpret_cast<void*>(&OpenIfpHook),
         reinterpret_cast<void**>(&g_openIfp)},
        {game::kIfpFindCall, reinterpret_cast<void*>(&FindIfpHook),
         reinterpret_cast<void**>(&g_findIfp)},
        {game::kIfpCloseCall, reinterpret_cast<void*>(&CloseIfpHook),
         reinterpret_cast<void**>(&g_closeIfp)},
        {game::kDatOpenCall, reinterpret_cast<void*>(&OpenDatHook),
         reinterpret_cast<void**>(&g_openDat)},
        {game::kDatFindCall, reinterpret_cast<void*>(&FindDatHook),
         reinterpret_cast<void**>(&g_findDat)},
        {game::kDatCloseCall, reinterpret_cast<void*>(&CloseDatHook),
         reinterpret_cast<void**>(&g_closeDat)},
    };
    for (const Redirect& redirect : redirects) {
        if (!core::CallSiteUsable(redirect.site)) {
            core::Log("cutscene: file hooks not installed; cutscenes read %s", kArchive);
            return false;
        }
    }
    for (const Redirect& redirect : redirects) {
        core::RedirectCall(redirect.site, redirect.replacement, redirect.previous);
    }
    return true;
}

FileSources LastFileSources() {
    return g_sources;
}

}  // namespace cutscene
