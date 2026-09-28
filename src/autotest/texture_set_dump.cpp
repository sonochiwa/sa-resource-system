#include "autotest/texture_set_dump.h"

#include "autotest/dump_text.h"
#include "autotest/txd_dump.h"
#include "core/file.h"
#include "core/log.h"
#include "core/module.h"
#include "core/pattern_hook.h"
#include "game/addresses.h"
#include "game/game_api.h"
#include "game/loader_addresses.h"
#include "game/ui_addresses.h"
#include "ui/dictionary_hooks.h"
#include "ui/texture_sets.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <string>
#include <vector>

namespace autotest {
namespace {

using SlotByNameFunction = int32_t(__cdecl*)(const char*);
using RemoveTxdSlotFunction = void(__cdecl*)(int32_t);
using LoadTxdFileFunction = bool(__cdecl*)(int32_t, const char*);
using LoadTexDictionaryFunction = game::RwTexDictionary*(__cdecl*)(const char*);
using TexDictionaryDestroyFunction = int32_t(__cdecl*)(game::RwTexDictionary*);

// The slots the engine fills by name while it starts (engine-name-magic.md
// 5.1); the menu, loading screen and script ones only while in use.
constexpr const char* kEngineSlots[] = {"fonts",     "ps2btns",   "hud",       "particle",
                                        "fx",        "grass_pc",  "loadsc0",   "frontend1",
                                        "frontend2", "frontend3", "frontend_pc", "script"};
// The TXD files the game loads by path, relative to the game directory;
// models\txd\*.txd are added from the directory.
constexpr const char* kFiles[] = {
    "models\\fonts.txd",       "models\\pcbtns.txd",    "models\\hud.txd",
    "models\\fronten1.txd",    "models\\fronten2.txd",  "models\\fronten3.txd",
    "models\\fronten_pc.txd",  "models\\particle.txd",  "models\\effectsPC.txd",
    "models\\grass\\plant1.txd", "models\\misc.txd",    "models\\generic\\wheels.txd",
};
// TEXDICTION dictionaries (commented out in vanilla default.dat).
constexpr const char* kTexDictionFiles[] = {"models\\misc.txd", "models\\generic\\wheels.txd"};
constexpr wchar_t kScriptDirectory[] = L"\\models\\txd";
constexpr const char* kScriptPrefix = "models\\txd\\";
constexpr const char* kTestSlot = "rs_autotest";
constexpr int kRadarTiles = 144;

const core::PatternSite* const kSites[] = {
    &game::kFindTxdSlot,   &game::kAddTxdSlot,        &game::kRemoveTxdSlot,
    &game::kLoadTxdFile,   &game::kLoadTexDictionary, &game::kTexDictionaryDestroy,
};

template <typename Function>
Function At(const core::PatternSite& site) {
    return reinterpret_cast<Function>(site.address);
}

// Replaces the slot number DictionaryBlock prints, which differs between
// runs that add slots of their own.
Lines Block(const std::string& label, game::RwTexDictionary* dictionary) {
    if (!dictionary) {
        return {label + ": not loaded"};
    }
    Lines lines = TextureLines(dictionary);
    lines.insert(lines.begin(),
                 Format("%s: %u textures", label.c_str(), static_cast<unsigned>(lines.size())));
    return lines;
}

void DumpEngineSlots() {
    for (const char* name : kEngineSlots) {
        const int32_t slot = At<SlotByNameFunction>(game::kFindTxdSlot)(name);
        Emit(Block(std::string("slot ") + name, slot >= 0 ? game::TxdDictionary(slot) : nullptr));
    }
}

bool Listed(const std::vector<std::string>& files, const std::string& file) {
    for (const std::string& listed : files) {
        if (_stricmp(listed.c_str(), file.c_str()) == 0) {
            return true;
        }
    }
    return false;
}

// The script dictionaries of the game directory, and with content those of
// texture folders, which stand for them once the files are gone.
std::vector<std::string> TxdFiles() {
    std::vector<std::string> files(std::begin(kFiles), std::end(kFiles));
    for (const std::wstring& name :
         core::ListFiles(core::GameDirectory() + kScriptDirectory, L"*.txd")) {
        files.push_back(kScriptPrefix + core::Narrow(name));
    }
    if (!ui::DictionaryHooksCreated()) {
        return files;
    }
    for (const ui::TextureSet* set : ui::FileSets()) {
        std::string file = set->manifest.StringOr("legacyTxd", "");
        std::replace(file.begin(), file.end(), '/', '\\');
        if (_strnicmp(file.c_str(), kScriptPrefix, std::strlen(kScriptPrefix)) == 0 &&
            !Listed(files, file)) {
            files.push_back(file);
        }
    }
    return files;
}

void DumpFiles() {
    for (const std::string& file : TxdFiles()) {
        if (!(ui::DictionaryHooksCreated() && ui::FindByFile(file)) &&
            !core::FileExists(core::GameDirectory() + L"\\" +
                              std::wstring(file.begin(), file.end()))) {
            Emit({"file " + file + ": missing"});
            continue;
        }
        const int32_t slot = At<SlotByNameFunction>(game::kAddTxdSlot)(kTestSlot);
        At<LoadTxdFileFunction>(game::kLoadTxdFile)(slot, file.c_str());
        Emit(Block("file " + file, game::TxdDictionary(slot)));
        At<RemoveTxdSlotFunction>(game::kRemoveTxdSlot)(slot);
    }
    for (const char* file : kTexDictionFiles) {
        game::RwTexDictionary* dictionary =
            At<LoadTexDictionaryFunction>(game::kLoadTexDictionary)(file);
        Emit(Block(std::string("texdiction ") + file, dictionary));
        if (dictionary) {
            At<TexDictionaryDestroyFunction>(game::kTexDictionaryDestroy)(dictionary);
        }
    }
}

// Radar tiles stream like model dictionaries; a tile the game has not
// loaded around the player is requested and released again.
void DumpRadar() {
    for (int tile = 0; tile < kRadarTiles; ++tile) {
        char name[16];
        std::snprintf(name, sizeof(name), "radar%02d", tile);
        const int32_t slot = At<SlotByNameFunction>(game::kFindTxdSlot)(name);
        if (slot < 0) {
            Emit({std::string("radar ") + name + ": no slot"});
            continue;
        }
        const bool loaded = game::TxdDictionary(slot) != nullptr;
        if (!loaded) {
            game::RequestModel(game::kTxdStreamingBase + slot, game::kStreamingGameRequired);
            game::LoadAllRequestedModels(false);
        }
        Emit(Block(std::string("radar ") + name, game::TxdDictionary(slot)));
        if (!loaded && game::TxdRefCount(slot) == 0) {
            game::RemoveModel(game::kTxdStreamingBase + slot);
        }
    }
}

}  // namespace

void DumpTextureSets() {
    for (const core::PatternSite* site : kSites) {
        if (!core::VerifyPattern(*site)) {
            core::Log("autotest: unexpected code, texture sets not dumped");
            return;
        }
    }
    DumpEngineSlots();
    DumpFiles();
    DumpRadar();
}

}  // namespace autotest
