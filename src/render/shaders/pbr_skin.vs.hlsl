// Vertex shader of the PBR path for skinned geometry: pbr.vs.hlsl after
// linear blend skinning with the bone matrices of the RenderWare skin plugin.

float4x4 worldViewProjection : register(c0);
float4 worldRows[3] : register(c4);
// Three rows per bone, bone space to object space, as
// _rpD3D9SkinVertexShaderMatrixUpdate writes them.
float4 bones[192] : register(c8);

struct Input {
    float3 position : POSITION;
    float3 normal : NORMAL;
    float2 uv0 : TEXCOORD0;
    float2 uv1 : TEXCOORD1;
    float4 colour : COLOR0;
    float4 tangent : TANGENT;
    float4 weights : BLENDWEIGHT;
    float4 indices : BLENDINDICES;
};

struct Output {
    float4 position : POSITION;
    float4 uv : TEXCOORD0;
    float3 worldPosition : TEXCOORD1;
    float3 normal : TEXCOORD2;
    float4 tangent : TEXCOORD3;
    float4 colour : TEXCOORD4;
};

float3 ToWorldDirection(float3 direction) {
    return float3(dot(worldRows[0].xyz, direction), dot(worldRows[1].xyz, direction),
                  dot(worldRows[2].xyz, direction));
}

float3 BoneTransform(float4 value, int bone) {
    return float3(dot(value, bones[bone]), dot(value, bones[bone + 1]),
                  dot(value, bones[bone + 2]));
}

Output main(Input input) {
    Output output;
    // RenderWare's skin instancing stores each bone index already times
    // three, the register stride of its own skin shader.
    const int4 bone = int4(input.indices);
    const float4 object = float4(input.position, 1.0);
    float3 position = 0.0;
    float3 normal = 0.0;
    float3 tangent = 0.0;
    [unroll] for (int i = 0; i < 4; ++i) {
        const float weight = input.weights[i];
        position += BoneTransform(object, bone[i]) * weight;
        normal += BoneTransform(float4(input.normal, 0.0), bone[i]) * weight;
        tangent += BoneTransform(float4(input.tangent.xyz, 0.0), bone[i]) * weight;
    }
    const float4 skinned = float4(position, 1.0);
    output.position = mul(skinned, worldViewProjection);
    output.worldPosition = float3(dot(worldRows[0], skinned), dot(worldRows[1], skinned),
                                  dot(worldRows[2], skinned));
    output.uv = float4(input.uv0, input.uv1);
    output.normal = ToWorldDirection(normal);
    output.tangent = float4(ToWorldDirection(tangent), input.tangent.w);
    output.colour = input.colour;
    return output;
}
