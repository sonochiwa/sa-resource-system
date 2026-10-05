#pragma once

#include <cstddef>
#include <cstdint>

// RenderWare 3.6 texture names and sampling constants the loader writes.
namespace game {

// The longest texture name. A TXD stores each name in a 32-byte field, which
// _rwD3D9NativeTextureRead (0x4CD820) hands to RwTextureSetName (call at
// 0x4CDD7F), and RwTextureSetName (0x7F38A0) keeps 31 characters of a longer
// name (mov byte ptr [edi+2Fh],0 at 0x7F3902). Materials look a texture up by
// their whole name, so a longer name would never be found.
constexpr size_t kMaxTextureName = 31;

// RwTextureFilterMode and RwTextureAddressMode, packed into filterAddressing
// as filter | addressU << 8 | addressV << 12.
constexpr uint32_t kFilterNearest = 1;
constexpr uint32_t kFilterLinear = 2;
constexpr uint32_t kFilterMipNearest = 3;
constexpr uint32_t kFilterMipLinear = 4;
constexpr uint32_t kFilterLinearMipNearest = 5;
constexpr uint32_t kFilterLinearMipLinear = 6;
constexpr uint32_t kAddressWrap = 1;
constexpr uint32_t kAddressMirror = 2;
constexpr uint32_t kAddressClamp = 3;

// glTF 2.0 sampler filters (magFilter, minFilter).
constexpr int kGltfNearest = 9728;
constexpr int kGltfLinear = 9729;
constexpr int kGltfNearestMipmapNearest = 9984;
constexpr int kGltfLinearMipmapNearest = 9985;
constexpr int kGltfNearestMipmapLinear = 9986;
constexpr int kGltfLinearMipmapLinear = 9987;

// A filter mode as the glTF sampler that samples the same way: the minFilter,
// and whether magFilter is NEAREST.
struct FilterSampling {
    uint32_t mode;
    int gltfMinFilter;
    bool point;
};

// RwD3D9SetTexture (0x7FDE70) reads a {minMag, mip} D3DTEXTUREFILTERTYPE pair
// per filter mode from its table at 0x884950 (mov ebx,[ebp*8+884950h] at
// 0x7FDF6A, mov ebp,[ebp*8+884954h] at 0x7FDF83) and sets D3DSAMP_MAGFILTER
// and MINFILTER to the first, D3DSAMP_MIPFILTER to the second: 1 point/none,
// 2 linear/none, 3 point/point, 4 linear/point, 5 point/linear, 6
// linear/linear. So mode 4 (rwFILTERMIPLINEAR) is LINEAR_MIPMAP_NEAREST and
// mode 5 (rwFILTERLINEARMIPNEAREST) NEAREST_MIPMAP_LINEAR. Modes 0 and past 6
// have no glTF sampler.
constexpr FilterSampling kFilterSamplings[] = {
    {kFilterNearest, kGltfNearest, true},
    {kFilterLinear, kGltfLinear, false},
    {kFilterMipNearest, kGltfNearestMipmapNearest, true},
    {kFilterMipLinear, kGltfLinearMipmapNearest, false},
    {kFilterLinearMipNearest, kGltfNearestMipmapLinear, true},
    {kFilterLinearMipLinear, kGltfLinearMipmapLinear, false},
};

}  // namespace game
