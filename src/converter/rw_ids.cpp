#include "converter/rw_ids.h"

#include "converter/ascii_text.h"

#include <algorithm>
#include <iterator>

namespace {

struct ChunkNameEntry {
    uint32_t id;
    const char* name;
};

// Sorted by identifier. Core and toolkit names follow the RenderWare 3.6 SDK;
// the 0x0253F2xx block is Rockstar's vendor range.
constexpr ChunkNameEntry kChunkNames[] = {
    {0x00000001, "Struct"},
    {0x00000002, "String"},
    {0x00000003, "Extension"},
    {0x00000005, "Camera"},
    {0x00000006, "Texture"},
    {0x00000007, "Material"},
    {0x00000008, "Material List"},
    {0x00000009, "Atomic Section"},
    {0x0000000A, "Plane Section"},
    {0x0000000B, "World"},
    {0x0000000C, "Spline"},
    {0x0000000D, "Matrix"},
    {0x0000000E, "Frame List"},
    {0x0000000F, "Geometry"},
    {0x00000010, "Clump"},
    {0x00000012, "Light"},
    {0x00000013, "Unicode String"},
    {0x00000014, "Atomic"},
    {0x00000015, "Texture Native"},
    {0x00000016, "Texture Dictionary"},
    {0x00000017, "Animation Database"},
    {0x00000018, "Image"},
    {0x00000019, "Skin Animation"},
    {0x0000001A, "Geometry List"},
    {0x0000001B, "Anim Animation"},
    {0x0000001C, "Team"},
    {0x0000001D, "Crowd"},
    {0x0000001E, "Delta Morph Animation"},
    {0x0000001F, "Right To Render"},
    {0x00000020, "MultiTexture Effect Native"},
    {0x00000021, "MultiTexture Effect Dictionary"},
    {0x00000022, "Team Dictionary"},
    {0x00000023, "Platform Independent Texture Dictionary"},
    {0x00000024, "Table of Contents"},
    {0x00000025, "Particle Standard Global Data"},
    {0x00000026, "AltPipe"},
    {0x00000027, "Platform Independent Peds"},
    {0x00000028, "Patch Mesh"},
    {0x00000029, "Chunk Group Start"},
    {0x0000002A, "Chunk Group End"},
    {0x0000002B, "UV Animation Dictionary"},
    {0x0000002C, "Coll Tree"},
    {0x00000101, "Metrics PLG"},
    {0x00000102, "Spline PLG"},
    {0x00000103, "Stereo PLG"},
    {0x00000104, "VRML PLG"},
    {0x00000105, "Morph PLG"},
    {0x00000106, "PVS PLG"},
    {0x00000107, "Memory Leak PLG"},
    {0x00000108, "Animation PLG"},
    {0x00000109, "Gloss PLG"},
    {0x0000010A, "Logo PLG"},
    {0x0000010B, "Memory Info PLG"},
    {0x0000010C, "Random PLG"},
    {0x0000010D, "PNG Image PLG"},
    {0x0000010E, "Bone PLG"},
    {0x0000010F, "VRML Anim PLG"},
    {0x00000110, "Sky Mipmap Val"},
    {0x00000111, "MRM PLG"},
    {0x00000112, "LOD Atomic PLG"},
    {0x00000113, "ME PLG"},
    {0x00000114, "Lightmap PLG"},
    {0x00000115, "Refine PLG"},
    {0x00000116, "Skin PLG"},
    {0x00000117, "Label PLG"},
    {0x00000118, "Particles PLG"},
    {0x00000119, "GeomTX PLG"},
    {0x0000011A, "Synth Core PLG"},
    {0x0000011B, "STQPP PLG"},
    {0x0000011C, "Part PP PLG"},
    {0x0000011D, "Collision PLG"},
    {0x0000011E, "HAnim PLG"},
    {0x0000011F, "User Data PLG"},
    {0x00000120, "Material Effects PLG"},
    {0x00000121, "Particle System PLG"},
    {0x00000122, "Delta Morph PLG"},
    {0x00000123, "Patch PLG"},
    {0x00000124, "Team PLG"},
    {0x00000125, "Crowd PP PLG"},
    {0x00000126, "Mip Split PLG"},
    {0x00000127, "Anisotropy PLG"},
    {0x00000129, "GCN Material PLG"},
    {0x0000012A, "Geometric PVS PLG"},
    {0x0000012B, "XBOX Material PLG"},
    {0x0000012C, "Multi Texture PLG"},
    {0x0000012D, "Chain PLG"},
    {0x0000012E, "Toon PLG"},
    {0x0000012F, "PTank PLG"},
    {0x00000130, "Particle Standard PLG"},
    {0x00000131, "PDS PLG"},
    {0x00000132, "PrtAdv PLG"},
    {0x00000133, "Normal Map PLG"},
    {0x00000134, "ADC PLG"},
    {0x00000135, "UV Animation PLG"},
    {0x0000050E, "Bin Mesh PLG"},
    {0x00000510, "Native Data PLG"},
    {0x00000511, "Vertex Format PLG"},
    {0x0253F200, "Visibility Atomic"},
    {0x0253F201, "Visibility Clump"},
    {0x0253F202, "Visibility Frame"},
    {0x0253F2F2, "Extra Normals"},
    {0x0253F2F3, "Pipeline Set"},
    {0x0253F2F4, "Environment Atomic"},
    {0x0253F2F5, "TXD Store Link"},
    {0x0253F2F6, "Specular Material"},
    {0x0253F2F8, "2D Effect"},
    {0x0253F2F9, "Night Vertex Colours"},
    {0x0253F2FA, "Collision Model"},
    {0x0253F2FB, "Anim Blend Clump"},
    {0x0253F2FC, "Reflection Material"},
    {0x0253F2FD, "Breakable Model"},
    {0x0253F2FE, "Node Name"},
};

}

const char* ChunkName(uint32_t id) {
    const auto found = std::lower_bound(
        std::begin(kChunkNames), std::end(kChunkNames), id,
        [](const ChunkNameEntry& entry, uint32_t value) { return entry.id < value; });
    if (found == std::end(kChunkNames) || found->id != id) {
        return nullptr;
    }
    return found->name;
}

std::string FormatChunkId(uint32_t id) {
    return FormatHex(id, 8);
}

std::string ChunkLabel(uint32_t id) {
    const char* name = ChunkName(id);
    return FormatChunkId(id) + " " + (name != nullptr ? name : "(unknown)");
}

uint32_t DecodeLibraryVersion(uint32_t libraryId) {
    // Stamps before 3.1 store the bare version; later stamps pack it into the
    // high 16 bits next to a build number.
    if ((libraryId & 0xFFFF0000) == 0) {
        return libraryId << 8;
    }
    return (((libraryId >> 14) & 0x3FF00) + 0x30000) | ((libraryId >> 16) & 0x3F);
}

std::string FormatLibraryVersion(uint32_t version) {
    return std::to_string((version >> 16) & 0xF) + "." + std::to_string((version >> 12) & 0xF) +
           "." + std::to_string((version >> 8) & 0xF) + "." + std::to_string(version & 0xFF);
}
