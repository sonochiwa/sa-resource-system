// Vertex shader of the PBR path for rigid geometry. It reads RenderWare's own
// vertex stream, the tangent stream when the geometry has one and constant
// defaults for any element RenderWare did not instance, and hands world-space
// data to pbr.ps.hlsl.

// The transposed world-view-projection matrix RenderWare composes for its own
// shaders, and the object-to-world matrix as three rows.
float4x4 worldViewProjection : register(c0);
float4 worldRows[3] : register(c4);

struct Input {
    float3 position : POSITION;
    float3 normal : NORMAL;
    float2 uv0 : TEXCOORD0;
    float2 uv1 : TEXCOORD1;
    float4 colour : COLOR0;
    float4 tangent : TANGENT;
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

Output main(Input input) {
    Output output;
    const float4 position = float4(input.position, 1.0);
    output.position = mul(position, worldViewProjection);
    output.worldPosition = float3(dot(worldRows[0], position), dot(worldRows[1], position),
                                  dot(worldRows[2], position));
    output.uv = float4(input.uv0, input.uv1);
    output.normal = ToWorldDirection(input.normal);
    output.tangent = float4(ToWorldDirection(input.tangent.xyz), input.tangent.w);
    output.colour = input.colour;
    return output;
}
