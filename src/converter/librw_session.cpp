#include "converter/librw_session.h"

#include "converter/ascii_text.h"
#include "converter/raster_decode.h"
#include "converter/rw_ids.h"

// librw's headers are written for its own warning level; they are held to it
// here so that Level4 applies to this file's code only.
#pragma warning(push, 3)
#include <rw.h>
#pragma warning(pop)

#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <fcntl.h>
#include <io.h>
#include <share.h>
#include <sys/stat.h>
#include <vector>

namespace {

// librw reports errors only as text on stderr; longer output is truncated.
constexpr long long kMaxCapturedBytes = 64 * 1024;

using GuardedCall = void (*)(void* context);

struct ClumpJob {
    uint8_t* data;
    uint32_t size;
    LibrwClumpLoad* load;
};

struct TxdJob {
    uint8_t* data;
    uint32_t size;
    LibrwTxdLoad* load;
};

// Runs a librw call under structured exception handling, so an access
// violation on one malformed file is recorded instead of ending the scan.
DWORD RunGuarded(GuardedCall call, void* context) {
    __try {
        call(context);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return GetExceptionCode();
    }
    return 0;
}

// FNV-1a over a byte range, continuing from hash.
uint64_t HashBytes(uint64_t hash, const void* data, size_t size) {
    constexpr uint64_t kPrime = 0x100000001B3ull;
    const uint8_t* bytes = static_cast<const uint8_t*>(data);
    for (size_t i = 0; i < size; ++i) {
        hash = (hash ^ bytes[i]) * kPrime;
    }
    return hash;
}

constexpr uint64_t kHashSeed = 0xCBF29CE484222325ull;

// Per-vertex key over the attributes a morph target cannot change: texture
// coordinates and skin bone indices and weights.
std::vector<uint64_t> VertexKeys(const rw::Geometry* geometry, const rw::Skin* skin) {
    std::vector<uint64_t> keys(static_cast<size_t>(geometry->numVertices), kHashSeed);
    for (size_t i = 0; i < keys.size(); ++i) {
        if (geometry->numTexCoordSets > 0 && geometry->texCoords[0] != nullptr) {
            keys[i] = HashBytes(keys[i], &geometry->texCoords[0][i], sizeof(rw::TexCoords));
        }
        if (skin != nullptr) {
            keys[i] = HashBytes(keys[i], skin->indices + 4 * i, 4);
            keys[i] = HashBytes(keys[i], skin->weights + 4 * i, 4 * sizeof(float));
        }
    }
    return keys;
}

// Hashes that ignore vertex and triangle order: the sorted vertex keys, and
// the sorted triangles written as vertex keys, rotated to start at the
// smallest key so the winding is kept.
void HashUnordered(const rw::Geometry* geometry, const std::vector<uint64_t>& keys,
                   LibrwGeometryShape& shape) {
    std::vector<uint64_t> sorted = keys;
    std::sort(sorted.begin(), sorted.end());
    shape.vertexKeySetHash =
        HashBytes(kHashSeed, sorted.data(), sorted.size() * sizeof(uint64_t));
    std::vector<uint64_t> triangles;
    for (int32_t i = 0; geometry->triangles != nullptr && i < geometry->numTriangles; ++i) {
        const rw::Triangle& triangle = geometry->triangles[i];
        uint64_t corners[3] = {keys[triangle.v[0]], keys[triangle.v[1]], keys[triangle.v[2]]};
        std::rotate(corners, std::min_element(corners, corners + 3), corners + 3);
        uint64_t hash = HashBytes(kHashSeed, corners, sizeof(corners));
        triangles.push_back(HashBytes(hash, &triangle.matId, sizeof(triangle.matId)));
    }
    std::sort(triangles.begin(), triangles.end());
    shape.triangleSetHash =
        HashBytes(kHashSeed, triangles.data(), triangles.size() * sizeof(uint64_t));
}

LibrwGeometryShape DescribeGeometry(const rw::Geometry* geometry) {
    LibrwGeometryShape shape;
    shape.vertices = static_cast<uint32_t>(geometry->numVertices);
    shape.triangles = static_cast<uint32_t>(geometry->numTriangles);
    shape.materials = static_cast<uint32_t>(geometry->matList.numMaterials);
    const size_t vertices = static_cast<size_t>(geometry->numVertices);
    if (geometry->triangles != nullptr) {
        shape.triangleHash = HashBytes(kHashSeed, geometry->triangles,
                                       sizeof(rw::Triangle) * geometry->numTriangles);
    }
    if (geometry->numTexCoordSets > 0 && geometry->texCoords[0] != nullptr) {
        shape.texCoordHash =
            HashBytes(kHashSeed, geometry->texCoords[0], sizeof(rw::TexCoords) * vertices);
    }
    if (geometry->numMorphTargets > 0 && geometry->morphTargets[0].vertices != nullptr) {
        shape.positionHash = HashBytes(kHashSeed, geometry->morphTargets[0].vertices,
                                       sizeof(rw::V3d) * vertices);
    }
    const rw::Skin* skin = rw::Skin::get(geometry);
    shape.skinned = skin != nullptr;
    if (skin != nullptr) {
        shape.skinHash = HashBytes(kHashSeed, skin->indices, 4 * vertices);
        shape.skinHash = HashBytes(shape.skinHash, skin->weights, 4 * sizeof(float) * vertices);
    }
    HashUnordered(geometry, VertexKeys(geometry, skin), shape);
    return shape;
}

LibrwClumpShape DescribeClump(rw::Clump* clump) {
    LibrwClumpShape shape;
    for (rw::LLLink* link = clump->atomics.link.next; link != clump->atomics.end();
         link = link->next) {
        const rw::Atomic* atomic = rw::Atomic::fromClump(link);
        shape.atomics.push_back(atomic->geometry != nullptr ? DescribeGeometry(atomic->geometry)
                                                            : LibrwGeometryShape{});
    }
    return shape;
}

// Reads clumps until the stream ends; player.img clothes hold three.
void ReadClumps(rw::StreamMemory& stream, rw::ChunkHeaderInfo& header, LibrwClumpLoad& load) {
    if (header.type != rw::ID_CLUMP) {
        load.error = "expected a Clump chunk, found " + ChunkLabel(header.type);
        return;
    }
    while (header.type == rw::ID_CLUMP) {
        rw::Clump* clump = rw::Clump::streamRead(&stream);
        if (clump == nullptr) {
            load.error = "Clump::streamRead failed on clump " + std::to_string(load.clumps.size());
            return;
        }
        if (load.clumps.empty()) {
            load.atomics = static_cast<uint32_t>(clump->countAtomics());
        }
        load.clumps.push_back(DescribeClump(clump));
        clump->destroy();
        if (!rw::readChunkHeaderInfo(&stream, &header)) {
            header.type = 0;
        }
    }
    load.ok = true;
}

void LoadClumpJob(void* context) {
    ClumpJob& job = *static_cast<ClumpJob*>(context);
    LibrwClumpLoad& load = *job.load;
    rw::StreamMemory stream;
    stream.open(job.data, job.size);
    rw::ChunkHeaderInfo header{};
    if (!rw::readChunkHeaderInfo(&stream, &header)) {
        load.error = "cannot read the first chunk header";
        return;
    }
    // San Andreas stores UV animations in a dictionary in front of the clump;
    // materials look their animations up in the current dictionary by name.
    rw::UVAnimDictionary* uvAnimations = nullptr;
    if (header.type == rw::ID_UVANIMDICT) {
        uvAnimations = rw::UVAnimDictionary::streamRead(&stream);
        if (uvAnimations == nullptr) {
            load.error = "UVAnimDictionary::streamRead failed";
            return;
        }
        rw::currentUVAnimDictionary = uvAnimations;
        if (!rw::readChunkHeaderInfo(&stream, &header)) {
            header.type = 0;
        }
    }
    ReadClumps(stream, header, load);
    rw::currentUVAnimDictionary = nullptr;
    if (uvAnimations != nullptr) {
        uvAnimations->destroy();
    }
}

LibrwTextureDecode DecodeTexture(rw::Texture* texture) {
    LibrwTextureDecode decode;
    decode.name = texture->name;
    if (texture->raster == nullptr) {
        decode.error = "texture has no raster";
        return decode;
    }
    RgbaImage image;
    DecodePath path = DecodePath::Librw;
    decode.ok = DecodeRasterToRgba(texture->raster, image, path, decode.error);
    decode.expandedPalette = path == DecodePath::PaletteExpansion;
    decode.width = image.width;
    decode.height = image.height;
    return decode;
}

void LoadTxdJob(void* context) {
    TxdJob& job = *static_cast<TxdJob*>(context);
    LibrwTxdLoad& load = *job.load;
    rw::StreamMemory stream;
    stream.open(job.data, job.size);
    rw::ChunkHeaderInfo header{};
    if (!rw::readChunkHeaderInfo(&stream, &header) || header.type != rw::ID_TEXDICTIONARY) {
        load.error = "expected a Texture Dictionary chunk, found " + ChunkLabel(header.type);
        return;
    }
    rw::TexDictionary* txd = rw::TexDictionary::streamRead(&stream);
    if (txd == nullptr) {
        load.error = "TexDictionary::streamRead failed";
        return;
    }
    load.ok = true;
    for (rw::LLLink* link = txd->textures.link.next; link != txd->textures.end();
         link = link->next) {
        load.textures.push_back(DecodeTexture(rw::Texture::fromDict(link)));
    }
    txd->destroy();
}

rw::PluginList* OwnerPluginList(uint32_t ownerType) {
    switch (ownerType) {
    case kChunkClump:
        return &rw::Clump::s_plglist;
    case kChunkAtomic:
        return &rw::Atomic::s_plglist;
    case kChunkGeometry:
        return &rw::Geometry::s_plglist;
    case kChunkMaterial:
        return &rw::Material::s_plglist;
    case kChunkTexture:
    case kChunkTextureNative:
        return &rw::Texture::s_plglist;
    case kChunkFrameList:
        return &rw::Frame::s_plglist;
    case kChunkTexDictionary:
        return &rw::TexDictionary::s_plglist;
    case kChunkLight:
        return &rw::Light::s_plglist;
    case kChunkCamera:
        return &rw::Camera::s_plglist;
    default:
        return nullptr;
    }
}

// librw prefixes each message with the absolute path of its source file.
std::string StripSourcePath(const std::string& line) {
    const size_t source = line.find(".cpp:");
    if (source == std::string::npos) {
        return line;
    }
    const size_t slash = line.find_last_of("\\/", source);
    return slash == std::string::npos ? line : line.substr(slash + 1);
}

void AppendFirstMessage(LibrwLoad& load) {
    if (!load.ok && !load.messages.empty()) {
        load.error += ": " + load.messages.front();
    }
}

}

LibrwSession::~LibrwSession() {
    StopCapture();
    if (engineStarted) {
        rw::Engine::stop();
        rw::Engine::close();
        rw::Engine::term();
    }
}

bool LibrwSession::Start(std::string& error) {
    rw::platform = rw::PLATFORM_D3D9;
    if (!rw::Engine::init()) {
        error = "rw::Engine::init failed";
        return false;
    }
    rw::registerMeshPlugin();
    rw::registerNativeDataPlugin();
    rw::registerAtomicRightsPlugin();
    rw::registerMaterialRightsPlugin();
    rw::registerSkinPlugin();
    rw::registerUserDataPlugin();
    rw::registerHAnimPlugin();
    rw::registerMatFXPlugin();
    rw::registerUVAnimPlugin();
    rw::registerAnisotropyPlugin();
    rw::ps2::registerADCPlugin();
    if (!rw::Engine::open(nullptr) || !rw::Engine::start()) {
        error = "cannot open the librw engine";
        return false;
    }
    engineStarted = true;
    // Materials keep only texture names: nothing is looked up or read from disk.
    rw::Texture::setLoadTextures(false);
    rw::Texture::setCreateDummies(true);
    rw::TexDictionary::setCurrent(nullptr);
    return StartCapture(error);
}

bool LibrwSession::StartCapture(std::string& error) {
    wchar_t directory[MAX_PATH];
    wchar_t file[MAX_PATH];
    if (GetTempPathW(MAX_PATH, directory) == 0 ||
        GetTempFileNameW(directory, L"rwc", 0, file) == 0) {
        error = "cannot create a temporary file for librw messages (error " +
                std::to_string(GetLastError()) + ")";
        return false;
    }
    capturePath = file;
    if (_wsopen_s(&captureFd, file, _O_RDWR | _O_BINARY | _O_TRUNC, _SH_DENYNO,
                  _S_IREAD | _S_IWRITE) != 0) {
        captureFd = -1;
        error = "cannot open the librw message file";
        return false;
    }
    std::fflush(stderr);
    savedStderrFd = _dup(_fileno(stderr));
    if (savedStderrFd < 0 || _dup2(captureFd, _fileno(stderr)) != 0) {
        error = "cannot redirect stderr for librw messages";
        return false;
    }
    return true;
}

void LibrwSession::StopCapture() {
    if (savedStderrFd >= 0) {
        std::fflush(stderr);
        _dup2(savedStderrFd, _fileno(stderr));
        _close(savedStderrFd);
        savedStderrFd = -1;
    }
    if (captureFd >= 0) {
        _close(captureFd);
        captureFd = -1;
    }
    if (!capturePath.empty()) {
        DeleteFileW(capturePath.c_str());
        capturePath.clear();
    }
}

void LibrwSession::BeginCapture() {
    std::fflush(stderr);
    _chsize_s(captureFd, 0);
    _lseeki64(captureFd, 0, SEEK_SET);
}

std::vector<std::string> LibrwSession::EndCapture() {
    std::fflush(stderr);
    const long long length = std::min(_lseeki64(captureFd, 0, SEEK_END), kMaxCapturedBytes);
    std::string text;
    if (length > 0) {
        text.resize(static_cast<size_t>(length));
        _lseeki64(captureFd, 0, SEEK_SET);
        const int read = _read(captureFd, text.data(), static_cast<unsigned int>(length));
        text.resize(read > 0 ? static_cast<size_t>(read) : 0);
    }
    std::vector<std::string> lines;
    size_t begin = 0;
    while (begin < text.size()) {
        size_t end = text.find('\n', begin);
        end = end == std::string::npos ? text.size() : end;
        const std::string line = TrimAscii(std::string_view(text).substr(begin, end - begin));
        if (!line.empty()) {
            lines.push_back(StripSourcePath(line));
        }
        begin = end + 1;
    }
    return lines;
}

LibrwClumpLoad LibrwSession::LoadClump(std::vector<uint8_t>& bytes) {
    LibrwClumpLoad load;
    ClumpJob job{bytes.data(), static_cast<uint32_t>(bytes.size()), &load};
    BeginCapture();
    const DWORD exception = RunGuarded(LoadClumpJob, &job);
    load.messages = EndCapture();
    rw::currentUVAnimDictionary = nullptr;
    if (exception != 0) {
        load.ok = false;
        load.error = "exception " + FormatHex(exception, 8) + " inside librw";
    }
    AppendFirstMessage(load);
    return load;
}

LibrwTxdLoad LibrwSession::LoadTexDictionary(std::vector<uint8_t>& bytes) {
    LibrwTxdLoad load;
    TxdJob job{bytes.data(), static_cast<uint32_t>(bytes.size()), &load};
    BeginCapture();
    const DWORD exception = RunGuarded(LoadTxdJob, &job);
    load.messages = EndCapture();
    if (exception != 0) {
        load.ok = false;
        load.error = "exception " + FormatHex(exception, 8) + " inside librw";
    }
    AppendFirstMessage(load);
    return load;
}

PluginSupport LibrwSession::QueryPlugin(uint32_t ownerType, uint32_t pluginId) const {
    rw::PluginList* list = OwnerPluginList(ownerType);
    if (list == nullptr) {
        return PluginSupport::NoPluginList;
    }
    for (rw::LLLink* link = list->plugins.link.next; link != list->plugins.end();
         link = link->next) {
        const rw::Plugin* plugin = LLLinkGetData(link, rw::Plugin, inParentList);
        if (plugin->id == pluginId && plugin->read != nullptr) {
            return PluginSupport::Read;
        }
    }
    return PluginSupport::Skipped;
}
