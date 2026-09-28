#include "render/shader_set.h"

#include "core/log.h"
#include "core/module.h"
#include "game/render_api.h"
#include "resource.h"

#include <d3d9.h>

#include <algorithm>
#include <cstring>
#include <map>
#include <utility>
#include <vector>

namespace render {
namespace {

// The defaults of elements RenderWare may leave out. A tangent sign of 0
// tells the pixel shader to derive the texture frame from derivatives.
struct ConstantVertex {
    float normal[3];
    float uv0[2];
    float uv1[2];
    D3DCOLOR colour;
    float tangent[4];
};
constexpr ConstantVertex kDefaults = {
    {0.0f, 0.0f, 1.0f}, {0.0f, 0.0f}, {0.0f, 0.0f}, 0xFFFFFFFF, {1.0f, 0.0f, 0.0f, 0.0f}};
// Some drivers check the buffer against the vertex range of the draw even
// with stride 0, so the buffer is larger than the one vertex it holds.
constexpr UINT kConstantBufferSize = 64 * 1024;

struct Wanted {
    BYTE usage;
    BYTE index;
    BYTE type;
    WORD offset;
};
constexpr Wanted kWanted[] = {
    {D3DDECLUSAGE_NORMAL, 0, D3DDECLTYPE_FLOAT3, offsetof(ConstantVertex, normal)},
    {D3DDECLUSAGE_TEXCOORD, 0, D3DDECLTYPE_FLOAT2, offsetof(ConstantVertex, uv0)},
    {D3DDECLUSAGE_TEXCOORD, 1, D3DDECLTYPE_FLOAT2, offsetof(ConstantVertex, uv1)},
    {D3DDECLUSAGE_COLOR, 0, D3DDECLTYPE_D3DCOLOR, offsetof(ConstantVertex, colour)},
    {D3DDECLUSAGE_TANGENT, 0, D3DDECLTYPE_FLOAT4, offsetof(ConstantVertex, tangent)},
};

ShaderSet g_shaders;
bool g_loaded = false;
IDirect3DVertexBuffer9* g_constants = nullptr;
std::map<std::pair<void*, bool>, StreamLayout> g_layouts;

const void* ResourceBytes(int id) {
    HMODULE module = core::SelfModule();
    HRSRC resource = FindResourceW(module, MAKEINTRESOURCEW(id), MAKEINTRESOURCEW(10));
    HGLOBAL loaded = resource ? LoadResource(module, resource) : nullptr;
    const void* bytes = loaded ? LockResource(loaded) : nullptr;
    if (!bytes) {
        core::Log("shader resource %d: error %lu", id, GetLastError());
    }
    return bytes;
}

IDirect3DVertexBuffer9* CreateConstantStream() {
    auto* device = static_cast<IDirect3DDevice9*>(game::Direct3DDevice());
    IDirect3DVertexBuffer9* buffer = nullptr;
    void* data = nullptr;
    HRESULT result = device ? device->CreateVertexBuffer(kConstantBufferSize, D3DUSAGE_WRITEONLY,
                                                         0, D3DPOOL_MANAGED, &buffer, nullptr)
                            : E_POINTER;
    if (SUCCEEDED(result)) {
        result = buffer->Lock(0, kConstantBufferSize, &data, 0);
    }
    if (FAILED(result)) {
        core::Log("constant vertex stream: error 0x%08lX", static_cast<unsigned long>(result));
        if (buffer) {
            buffer->Release();
        }
        return nullptr;
    }
    auto* vertices = static_cast<ConstantVertex*>(data);
    std::fill(vertices, vertices + kConstantBufferSize / sizeof(ConstantVertex), kDefaults);
    buffer->Unlock();
    return buffer;
}

StreamLayout BuildLayout(void* stock, bool tangents) {
    StreamLayout layout;
    auto* declaration = static_cast<IDirect3DVertexDeclaration9*>(stock);
    UINT count = 0;
    if (!declaration || FAILED(declaration->GetDeclaration(nullptr, &count)) || count == 0) {
        return layout;
    }
    std::vector<D3DVERTEXELEMENT9> elements(count);
    if (FAILED(declaration->GetDeclaration(elements.data(), &count))) {
        return layout;
    }
    elements.resize(count - 1);
    WORD lastStream = 0;
    for (const D3DVERTEXELEMENT9& element : elements) {
        lastStream = std::max(lastStream, element.Stream);
    }
    layout.tangentStream = lastStream + 1u;
    layout.constantStream = lastStream + 2u;
    for (const Wanted& wanted : kWanted) {
        const bool present = std::any_of(elements.begin(), elements.end(), [&](const auto& e) {
            return e.Usage == wanted.usage && e.UsageIndex == wanted.index;
        });
        if (present) {
            continue;
        }
        const bool fromTangents = tangents && wanted.usage == D3DDECLUSAGE_TANGENT;
        elements.push_back({static_cast<WORD>(fromTangents ? layout.tangentStream
                                                           : layout.constantStream),
                            static_cast<WORD>(fromTangents ? 0 : wanted.offset), wanted.type,
                            D3DDECLMETHOD_DEFAULT, wanted.usage, wanted.index});
    }
    std::stable_sort(elements.begin(), elements.end(),
                     [](const auto& a, const auto& b) { return a.Stream < b.Stream; });
    elements.push_back(D3DDECL_END());
    layout.declaration = game::CreateVertexDeclaration(elements.data());
    if (!layout.declaration) {
        core::Log("PBR vertex declaration could not be created");
    }
    return layout;
}

}  // namespace

const ShaderSet& Shaders() {
    if (!g_loaded) {
        g_loaded = true;
        const void* rigid = ResourceBytes(IDR_PBR_VERTEX_SHADER);
        const void* skin = ResourceBytes(IDR_PBR_SKIN_VERTEX_SHADER);
        const void* pixel = ResourceBytes(IDR_PBR_PIXEL_SHADER);
        g_shaders.rigidVertex = rigid ? game::CreateVertexShader(rigid) : nullptr;
        g_shaders.skinVertex = skin ? game::CreateVertexShader(skin) : nullptr;
        g_shaders.pixel = pixel ? game::CreatePixelShader(pixel) : nullptr;
        core::Log("PBR shaders: rigid %s, skinned %s, pixel %s",
                  g_shaders.rigidVertex ? "ready" : "FAILED",
                  g_shaders.skinVertex ? "ready" : "FAILED",
                  g_shaders.pixel ? "ready" : "FAILED");
    }
    return g_shaders;
}

StreamLayout LayoutFor(void* stock, bool tangents) {
    const auto key = std::make_pair(stock, tangents);
    const auto found = g_layouts.find(key);
    if (found != g_layouts.end()) {
        return found->second;
    }
    const StreamLayout layout = BuildLayout(stock, tangents);
    g_layouts.emplace(key, layout);
    return layout;
}

void* ConstantStream() {
    if (!g_constants) {
        g_constants = CreateConstantStream();
    }
    return g_constants;
}

}  // namespace render
