#pragma once

#include <cstdint>

// The compiled PBR shaders (RCDATA, built by fxc from render\shaders) and the
// vertex declarations that feed them. RenderWare instances each geometry
// with a declaration of its own; the PBR one adds the tangent stream and
// takes every element the shaders read but RenderWare did not instance from
// a constant stream of defaults.
namespace render {

struct ShaderSet {
    void* rigidVertex = nullptr;
    void* skinVertex = nullptr;
    void* pixel = nullptr;
};

// Created on first use on the game thread; nullptr members on failure.
const ShaderSet& Shaders();

struct StreamLayout {
    // The PBR declaration, or nullptr when it cannot be built.
    void* declaration = nullptr;
    // Streams of the tangent buffer and of the constant defaults.
    uint32_t tangentStream = 0;
    uint32_t constantStream = 0;
};

// The declaration for RenderWare's declaration `stock`, with the tangent
// element on its own stream when `tangents`, else from the defaults.
StreamLayout LayoutFor(void* stock, bool tangents);

// The vertex buffer of constant defaults (IDirect3DVertexBuffer9*), bound
// with stride 0.
void* ConstantStream();

}  // namespace render
