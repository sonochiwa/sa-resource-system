#pragma once

#include <cstdint>
#include <string>
#include <vector>

// A headless librw engine (null device, Direct3D 9 platform) with only the
// stock RenderWare plugins attached, so Rockstar plugin chunks stay unknown to it.
struct LibrwLoad {
    bool ok = false;
    std::string error;
    // Diagnostics librw printed while loading, one per line.
    std::vector<std::string> messages;
};

struct LibrwTextureDecode {
    std::string name;
    bool ok = false;
    // Palettized rasters are expanded by raster_decode.cpp instead of librw.
    bool expandedPalette = false;
    std::string error;
    uint32_t width = 0;
    uint32_t height = 0;
};

// What librw read for one atomic's geometry. The hashes cover the triangle
// list with material indices, the first texture coordinate set, the skin
// bone indices and weights, and the morph target 0 positions, so two
// geometries can be compared without keeping their data.
struct LibrwGeometryShape {
    uint32_t vertices = 0;
    uint32_t triangles = 0;
    uint32_t materials = 0;
    bool skinned = false;
    uint64_t triangleHash = 0;
    uint64_t texCoordHash = 0;
    uint64_t skinHash = 0;
    uint64_t positionHash = 0;
    // Order-independent: equal when the vertices and triangles are the same
    // up to a reordering, compared by texture coordinates and skin data.
    uint64_t vertexKeySetHash = 0;
    uint64_t triangleSetHash = 0;
};

// One entry per atomic, in stream order.
struct LibrwClumpShape {
    std::vector<LibrwGeometryShape> atomics;
};

struct LibrwClumpLoad : LibrwLoad {
    // Atomics of the first clump.
    uint32_t atomics = 0;
    // Every clump of the file; a load fails when any clump fails.
    std::vector<LibrwClumpShape> clumps;
};

struct LibrwTxdLoad : LibrwLoad {
    std::vector<LibrwTextureDecode> textures;
};

enum class PluginSupport {
    Read,
    Skipped,
    NoPluginList,
};

class LibrwSession {
public:
    LibrwSession() = default;
    ~LibrwSession();
    LibrwSession(const LibrwSession&) = delete;
    LibrwSession& operator=(const LibrwSession&) = delete;

    bool Start(std::string& error);
    LibrwClumpLoad LoadClump(std::vector<uint8_t>& bytes);
    LibrwTxdLoad LoadTexDictionary(std::vector<uint8_t>& bytes);
    PluginSupport QueryPlugin(uint32_t ownerType, uint32_t pluginId) const;

private:
    bool StartCapture(std::string& error);
    void StopCapture();
    void BeginCapture();
    std::vector<std::string> EndCapture();

    bool engineStarted = false;
    int captureFd = -1;
    int savedStderrFd = -1;
    std::wstring capturePath;
};
