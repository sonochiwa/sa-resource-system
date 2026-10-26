#pragma once

#include "core/pattern_hook.h"

#include <cstdint>
#include <cstddef>

namespace game {

// Optional Debug observation of the native streamed-data consumers.
inline constexpr core::PatternSite kPlainSmoothRecording = {
    "CVehicleRecording::SmoothRecording", 0x45A0F0,
    "57 8B 7C 24 08 C1 E7 04 8B 8F 88 D8 97 00 8B 87 84 D8 97 00 "
    "83 E9 20 83 F9 20 76 46 53 BB E0 FF FF FF 56 8D 70 40 2B D8"};
inline constexpr core::PatternSite kPlainLoadScript = {
    "CStreamedScripts::LoadStreamedScript", 0x470840, "E9 7B 56 0F 01"};
inline constexpr core::PatternSite kPlainRemoveRecording = {
    "CVehicleRecording::RemoveRecordingFile", 0x45A0A0, "E9 4B A0 10 01"};
constexpr uintptr_t kPlainRecordingCount = 0x97F630;
constexpr uintptr_t kPlainRecordingTable = 0x97D880;
constexpr int32_t kPlainRecordingCapacity = 475;
constexpr int32_t kPlainScriptCapacity = 82;

// CText native main/mission TDAT buffers, for optional Debug byte comparisons.
constexpr uintptr_t kPlainText = 0xC1B340;
constexpr size_t kPlainMainTextData = 8;
constexpr size_t kPlainMissionTextData = 24;
inline constexpr core::PatternSite kPlainLoadMissionText = {
    "CText::LoadMissionText", 0x69FBF0, "83 EC 34 A0 10 29 B7 00 84 C0 55 8B E9 89"};
struct PlainTextData {
    const uint8_t* data;
    uint32_t bytes;
};
static_assert(sizeof(PlainTextData) == 8);

struct PlainRecording {
    int32_t number;
    uint8_t* data;
    int32_t bytes;
    int8_t users;
    uint8_t padding[3];
};
static_assert(sizeof(PlainRecording) == 16);

struct PlainRecordingFrame {
    uint32_t time;
    uint8_t state[28];
};
static_assert(sizeof(PlainRecordingFrame) == 32);

struct PlainScript {
    uint8_t* data;
    uint8_t users;
    uint8_t padding;
    int16_t fileIndex;
    char name[20];
    int32_t bytes;
};
static_assert(sizeof(PlainScript) == 32);

struct PlainScripts {
    PlainScript scripts[kPlainScriptCapacity];
    int32_t largest;
    int16_t count;
    uint16_t padding;
};
static_assert(sizeof(PlainScripts) == 0xA48);

}  // namespace game
