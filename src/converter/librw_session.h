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

struct LibrwClumpLoad : LibrwLoad {
    uint32_t atomics = 0;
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
