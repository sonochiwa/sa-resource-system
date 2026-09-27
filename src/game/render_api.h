#pragma once

#include "game/render_types.h"

#include <cstdint>

// The game's RenderWare Direct3D 9 functions the PBR path calls. Callable
// only after VerifyRenderFunctions() succeeded, and only on the game thread.
namespace game {

bool VerifyRenderFunctions();

// A pipeline with one Direct3D 9 all-in-one node, atomic or skin; nullptr on
// failure.
RxPipeline* CreateAllInOnePipeline(bool skin);

void* GetInstanceCallBack(RxPipelineNode* node);
void* GetReinstanceCallBack(RxPipelineNode* node);
void* GetLightingCallBack(RxPipelineNode* node);
RenderCallback GetRenderCallBack(RxPipelineNode* node);
void SetInstanceCallBack(RxPipelineNode* node, void* callback);
void SetReinstanceCallBack(RxPipelineNode* node, void* callback);
void SetLightingCallBack(RxPipelineNode* node, void* callback);
void SetRenderCallBack(RxPipelineNode* node, RenderCallback callback);

// Shaders and vertex declarations RenderWare owns; nullptr on failure.
void* CreateVertexShader(const void* bytecode);
void* CreatePixelShader(const void* bytecode);
void* CreateVertexDeclaration(const void* elements);

void SetVertexShader(void* shader);
void SetPixelShader(void* shader);
void SetVertexShaderConstant(uint32_t reg, const void* data, uint32_t count);
void SetPixelShaderConstant(uint32_t reg, const void* data, uint32_t count);
void SetVertexDeclaration(void* declaration);
void SetStreamSource(uint32_t stream, void* buffer, uint32_t offset, uint32_t stride);
void SetIndices(void* indexBuffer);
void DrawIndexedPrimitive(uint32_t type, int32_t baseVertex, uint32_t minIndex,
                          uint32_t numVertices, uint32_t startIndex, uint32_t primitiveCount);
void SetTexture(RwTexture* texture, uint32_t stage);
void SetRenderState(uint32_t state, uint32_t value);
uint32_t GetRenderState(uint32_t state);
void SetVertexAlpha(bool enable);

// Uploads nothing; makes the world matrix current for the next call.
void SetActiveWorldMatrix(const RwMatrix* world);
// The transposed world-view-projection matrix of the active world matrix
// and the current camera, as RenderWare's own shaders get it.
void GetComposedTransformMatrix(float (&matrix)[16]);
void EnableClippingIfNeeded(void* object, uint8_t type);
const RwMatrix* FrameLtm(RwFrame* frame);

RpSkin* GeometrySkin(RpGeometry* geometry);
// Three float4 rows per bone, bone to object space; `rows` must be 16-byte
// aligned and hold the skin's bone count.
void SkinBoneMatrices(RwMatrix* rows, RpAtomic* atomic, RpSkin* skin);

// The Direct3D 9 device, as an IDirect3DDevice9*.
void* Direct3DDevice();
RwCamera* CurrentCamera();
RpLight* AmbientLight();
RpLight* DirectLight();
int32_t ExtraDirectionalCount();
RpLight* ExtraDirectional(int32_t index);
RwRGBAReal FrameAmbientColour();
RwRGBAReal FrameDirectionalColour();
float EnvMapLightMultiplier();
RwTexture* WhiteTexture();
RxPipeline* CarPipeline();
RxPipeline* BuildingPipeline();
RxPipeline* NightPipeline();
RxPipeline* SkinPipeline();

}  // namespace game
