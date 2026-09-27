#include "game/render_api.h"

#include "game/render_addresses.h"

namespace game {
namespace {

template <typename Signature>
Signature* At(RenderFunction function) {
    return reinterpret_cast<Signature*>(kRenderFunctions[function].address);
}

template <typename T>
T Read(uintptr_t address) {
    return *reinterpret_cast<const T*>(address);
}

using RxLockedPipe = RxPipeline;

}  // namespace

bool VerifyRenderFunctions() {
    bool ok = true;
    for (const core::CodeSite& site : kRenderFunctions) {
        ok = core::VerifySite(site) && ok;
    }
    return ok;
}

RxPipeline* CreateAllInOnePipeline(bool skin) {
    RxPipeline* pipeline = At<RxPipeline*()>(kRxPipelineCreate)();
    if (!pipeline) {
        return nullptr;
    }
    RxNodeDefinition* node = skin ? At<RxNodeDefinition*()>(kGetSkinAllInOne)()
                                  : At<RxNodeDefinition*()>(kGetAtomicAllInOne)();
    RxLockedPipe* locked = At<RxLockedPipe*(RxPipeline*)>(kRxPipelineLock)(pipeline);
    const auto addFragment =
        At<RxLockedPipe*(RxLockedPipe*, uint32_t*, RxNodeDefinition*, ...)>(
            kRxLockedPipeAddFragment);
    if (!locked || !addFragment(locked, nullptr, node, nullptr) ||
        !At<RxPipeline*(RxLockedPipe*)>(kRxLockedPipeUnlock)(locked)) {
        return nullptr;
    }
    return pipeline;
}

void* GetInstanceCallBack(RxPipelineNode* node) {
    return At<void*(RxPipelineNode*)>(kGetInstanceCallBack)(node);
}

void* GetReinstanceCallBack(RxPipelineNode* node) {
    return At<void*(RxPipelineNode*)>(kGetReinstanceCallBack)(node);
}

void* GetLightingCallBack(RxPipelineNode* node) {
    return At<void*(RxPipelineNode*)>(kGetLightingCallBack)(node);
}

RenderCallback GetRenderCallBack(RxPipelineNode* node) {
    return At<RenderCallback(RxPipelineNode*)>(kGetRenderCallBack)(node);
}

void SetInstanceCallBack(RxPipelineNode* node, void* callback) {
    At<void(RxPipelineNode*, void*)>(kSetInstanceCallBack)(node, callback);
}

void SetReinstanceCallBack(RxPipelineNode* node, void* callback) {
    At<void(RxPipelineNode*, void*)>(kSetReinstanceCallBack)(node, callback);
}

void SetLightingCallBack(RxPipelineNode* node, void* callback) {
    At<void(RxPipelineNode*, void*)>(kSetLightingCallBack)(node, callback);
}

void SetRenderCallBack(RxPipelineNode* node, RenderCallback callback) {
    At<void(RxPipelineNode*, RenderCallback)>(kSetRenderCallBack)(node, callback);
}

void* CreateVertexShader(const void* bytecode) {
    void* shader = nullptr;
    return At<int32_t(const void*, void**)>(kCreateVertexShader)(bytecode, &shader) ? shader
                                                                                   : nullptr;
}

void* CreatePixelShader(const void* bytecode) {
    void* shader = nullptr;
    return At<int32_t(const void*, void**)>(kCreatePixelShader)(bytecode, &shader) ? shader
                                                                                  : nullptr;
}

void* CreateVertexDeclaration(const void* elements) {
    void* declaration = nullptr;
    return At<int32_t(const void*, void**)>(kCreateVertexDeclaration)(elements, &declaration)
               ? declaration
               : nullptr;
}

void SetVertexShader(void* shader) {
    At<void(void*)>(kSetVertexShader)(shader);
}

void SetPixelShader(void* shader) {
    At<void(void*)>(kSetPixelShader)(shader);
}

void SetVertexShaderConstant(uint32_t reg, const void* data, uint32_t count) {
    At<void(uint32_t, const void*, uint32_t)>(kSetVertexShaderConstant)(reg, data, count);
}

void SetPixelShaderConstant(uint32_t reg, const void* data, uint32_t count) {
    At<void(uint32_t, const void*, uint32_t)>(kSetPixelShaderConstant)(reg, data, count);
}

void SetVertexDeclaration(void* declaration) {
    At<void(void*)>(kSetVertexDeclaration)(declaration);
}

void SetStreamSource(uint32_t stream, void* buffer, uint32_t offset, uint32_t stride) {
    At<void(uint32_t, void*, uint32_t, uint32_t)>(kSetStreamSource)(stream, buffer, offset,
                                                                    stride);
}

void SetIndices(void* indexBuffer) {
    At<void(void*)>(kSetIndices)(indexBuffer);
}

void DrawIndexedPrimitive(uint32_t type, int32_t baseVertex, uint32_t minIndex,
                          uint32_t numVertices, uint32_t startIndex, uint32_t primitiveCount) {
    At<void(uint32_t, int32_t, uint32_t, uint32_t, uint32_t, uint32_t)>(kDrawIndexedPrimitive)(
        type, baseVertex, minIndex, numVertices, startIndex, primitiveCount);
}

void SetTexture(RwTexture* texture, uint32_t stage) {
    At<int32_t(RwTexture*, uint32_t)>(kSetTexture)(texture, stage);
}

void SetRenderState(uint32_t state, uint32_t value) {
    At<void(uint32_t, uint32_t)>(kSetRenderState)(state, value);
}

uint32_t GetRenderState(uint32_t state) {
    uint32_t value = 0;
    At<void(uint32_t, void*)>(kGetRenderState)(state, &value);
    return value;
}

void SetVertexAlpha(bool enable) {
    At<int32_t(int32_t)>(kVertexAlphaEnable)(enable ? 1 : 0);
}

void SetActiveWorldMatrix(const RwMatrix* world) {
    At<void(const RwMatrix*)>(kSetActiveWorldMatrix)(world);
}

void GetComposedTransformMatrix(float (&matrix)[16]) {
    At<void(void*)>(kGetComposedTransformMatrix)(matrix);
}

void EnableClippingIfNeeded(void* object, uint8_t type) {
    At<void(void*, uint32_t)>(kEnableClippingIfNeeded)(object, type);
}

const RwMatrix* FrameLtm(RwFrame* frame) {
    return At<const RwMatrix*(RwFrame*)>(kRwFrameGetLtm)(frame);
}

RpSkin* GeometrySkin(RpGeometry* geometry) {
    return At<RpSkin*(RpGeometry*)>(kSkinGeometryGetSkin)(geometry);
}

void SkinBoneMatrices(RwMatrix* rows, RpAtomic* atomic, RpSkin* skin) {
    At<void(RwMatrix*, RpAtomic*, RpSkin*)>(kSkinMatrixUpdate)(rows, atomic, skin);
}

void* Direct3DDevice() {
    return Read<void*>(kDirect3DDevice);
}

RwCamera* CurrentCamera() {
    const auto* engine = Read<RwCamera* const*>(kRwEngineInstance);
    return engine ? *engine : nullptr;
}

RpLight* AmbientLight() {
    return Read<RpLight*>(kAmbientLight);
}

RpLight* DirectLight() {
    return Read<RpLight*>(kDirectLight);
}

int32_t ExtraDirectionalCount() {
    return Read<int32_t>(kExtraDirectionalCount);
}

RpLight* ExtraDirectional(int32_t index) {
    return Read<RpLight*>(kExtraDirectionals + static_cast<uintptr_t>(index) * sizeof(void*));
}

RwRGBAReal FrameAmbientColour() {
    return Read<RwRGBAReal>(kFrameAmbientColour);
}

RwRGBAReal FrameDirectionalColour() {
    return Read<RwRGBAReal>(kFrameDirectionalColour);
}

float EnvMapLightMultiplier() {
    return Read<float>(kEnvMapLightMultiplier);
}

RwTexture* WhiteTexture() {
    return Read<RwTexture*>(kWhiteTexture);
}

RxPipeline* CarPipeline() {
    return Read<RxPipeline*>(kCarPipeline);
}

RxPipeline* BuildingPipeline() {
    return Read<RxPipeline*>(kBuildingPipeline);
}

RxPipeline* NightPipeline() {
    return Read<RxPipeline*>(kNightPipeline);
}

RxPipeline* SkinPipeline() {
    return Read<RxPipeline*>(kSkinPipeline);
}

}  // namespace game
