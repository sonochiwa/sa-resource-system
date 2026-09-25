#pragma once

#include <cstdint>
#include <string>

// RenderWare chunk and plugin identifiers used by the scanner. The full name
// table for reports lives in rw_ids.cpp.
constexpr uint32_t kChunkStruct = 0x01;
constexpr uint32_t kChunkString = 0x02;
constexpr uint32_t kChunkExtension = 0x03;
constexpr uint32_t kChunkCamera = 0x05;
constexpr uint32_t kChunkTexture = 0x06;
constexpr uint32_t kChunkMaterial = 0x07;
constexpr uint32_t kChunkMaterialList = 0x08;
constexpr uint32_t kChunkWorld = 0x0B;
constexpr uint32_t kChunkFrameList = 0x0E;
constexpr uint32_t kChunkGeometry = 0x0F;
constexpr uint32_t kChunkClump = 0x10;
constexpr uint32_t kChunkLight = 0x12;
constexpr uint32_t kChunkAtomic = 0x14;
constexpr uint32_t kChunkTextureNative = 0x15;
constexpr uint32_t kChunkTexDictionary = 0x16;
constexpr uint32_t kChunkGeometryList = 0x1A;
constexpr uint32_t kChunkUvAnimDictionary = 0x2B;
constexpr uint32_t kPluginMaterialEffects = 0x120;
constexpr uint32_t kPluginUvAnimation = 0x135;
constexpr uint32_t kPluginSpecularMaterial = 0x0253F2F6;

// Parent value recorded for chunks at the top level of a file.
constexpr uint32_t kNoParent = 0xFFFFFFFF;

// Returns the known name of a chunk or plugin identifier, or nullptr.
const char* ChunkName(uint32_t id);

// "0x0253F2F8 2D Effect", or "0x... (unknown)" when the identifier is not known.
std::string ChunkLabel(uint32_t id);

std::string FormatChunkId(uint32_t id);

// Converts a chunk library identifier stamp into a version such as 0x36003.
uint32_t DecodeLibraryVersion(uint32_t libraryId);

// Formats 0x36003 as "3.6.0.3".
std::string FormatLibraryVersion(uint32_t version);
