#include "render/geometry_table.h"

#include "core/hook.h"
#include "core/log.h"
#include "game/render_addresses.h"
#include "game/render_api.h"

#include <d3d9.h>

#include <cstring>
#include <mutex>
#include <unordered_map>
#include <utility>

namespace render {
namespace {

using DestroyFunction = int32_t(__cdecl*)(game::RpGeometry*);

struct GeometryData {
    std::vector<model::Tangent> tangents;
    IDirect3DVertexBuffer9* buffer = nullptr;
    bool failed = false;
};

DestroyFunction g_destroy = nullptr;
bool g_active = false;
std::mutex g_mutex;
std::unordered_map<const game::RpGeometry*, GeometryData> g_geometries;

IDirect3DVertexBuffer9* CreateBuffer(const std::vector<model::Tangent>& tangents) {
    auto* device = static_cast<IDirect3DDevice9*>(game::Direct3DDevice());
    const UINT size = static_cast<UINT>(tangents.size() * sizeof(model::Tangent));
    IDirect3DVertexBuffer9* buffer = nullptr;
    HRESULT result = device ? device->CreateVertexBuffer(size, D3DUSAGE_WRITEONLY, 0,
                                                         D3DPOOL_MANAGED, &buffer, nullptr)
                            : E_POINTER;
    void* data = nullptr;
    if (SUCCEEDED(result)) {
        result = buffer->Lock(0, size, &data, 0);
    }
    if (FAILED(result)) {
        core::Log("tangent vertex buffer of %u bytes: error 0x%08lX", size,
                  static_cast<unsigned long>(result));
        if (buffer) {
            buffer->Release();
        }
        return nullptr;
    }
    std::memcpy(data, tangents.data(), size);
    buffer->Unlock();
    return buffer;
}

// RpGeometryDestroy frees the geometry when its last reference goes.
int32_t __cdecl DestroyHook(game::RpGeometry* geometry) {
    if (geometry && geometry->refCount == 1) {
        std::lock_guard<std::mutex> lock(g_mutex);
        const auto found = g_geometries.find(geometry);
        if (found != g_geometries.end()) {
            if (found->second.buffer) {
                found->second.buffer->Release();
            }
            g_geometries.erase(found);
        }
    }
    return g_destroy(geometry);
}

}  // namespace

void AttachTangents(game::RpGeometry* geometry, std::vector<model::Tangent> tangents) {
    if (!g_active || !geometry ||
        tangents.size() != static_cast<size_t>(geometry->numVertices)) {
        return;
    }
    std::lock_guard<std::mutex> lock(g_mutex);
    GeometryData& data = g_geometries[geometry];
    if (data.buffer) {
        data.buffer->Release();
    }
    data = GeometryData{std::move(tangents), nullptr, false};
}

void* TangentBuffer(const game::RpGeometry* geometry) {
    std::lock_guard<std::mutex> lock(g_mutex);
    const auto found = g_geometries.find(geometry);
    if (found == g_geometries.end()) {
        return nullptr;
    }
    GeometryData& data = found->second;
    if (!data.buffer && !data.failed) {
        data.buffer = CreateBuffer(data.tangents);
        data.failed = data.buffer == nullptr;
    }
    return data.buffer;
}

bool CreateGeometryHooks() {
    g_active = core::CreateHook(game::kGeometryDestroyHook, reinterpret_cast<void*>(&DestroyHook),
                                reinterpret_cast<void**>(&g_destroy));
    return g_active;
}

}  // namespace render
