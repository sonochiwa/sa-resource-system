// Pixel shader of the PBR path: glTF metallic-roughness shading with GGX
// specular (height-correlated Smith visibility, Schlick Fresnel), Lambert
// diffuse, tangent-space normal maps, occlusion and emissive. Light comes
// from the game. Vehicles and peds take the world lights RenderWare holds for
// the entity being drawn: ambient, the directional sun and up to six extra
// directionals. Buildings take their prelit vertex colours, in which the
// game already blended day and night and baked the sun, plus the ambient
// light when the geometry is lit, and only the sun's specular lobe, dimmed
// where the prelight is dark. The material's environment map is the
// specular image-based term. Lighting runs in linear space; the
// game's colours and textures are sRGB and the frame buffer is not, so
// colours are linearised on input and encoded again before the game's linear
// fog, which the shader applies itself because shader model 3 bypasses the
// fixed-function fog.

sampler2D baseColourMap : register(s0);
sampler2D metallicRoughnessMap : register(s1);
sampler2D normalMap : register(s2);
sampler2D occlusionMap : register(s3);
sampler2D emissiveMap : register(s4);
sampler2D environmentMap : register(s5);

// Linear base colour factor (material colour) and alpha.
float4 baseColour : register(c0);
// Metallic, roughness, normal scale, occlusion strength.
float4 material : register(c1);
// Linear emissive factor; w is 1 when a normal map is bound.
float4 emissive : register(c2);
// UV set (0 or 1) of the base colour, metallic-roughness, normal and
// occlusion textures.
float4 texCoords : register(c3);
// x: UV set of the emissive texture; y: 1 for vehicles and peds, 0 for
// buildings; z: 1 when the vertex colours hold prelight; w: environment
// intensity.
float4 shading : register(c4);
// Linear ambient light; w is 1 when buildings add it to the prelight.
float4 ambient : register(c5);
float4 sunColour : register(c6);
// Direction towards the sun, world space.
float4 sunDirection : register(c7);
float4 eye : register(c8);
float4 cameraForward : register(c9);
// sRGB fog colour; w is 1 while fog is on.
float4 fogColour : register(c10);
// Fog start and end distance along the view axis.
float4 fogRange : register(c11);
float4 lightColours[6] : register(c12);
float4 lightDirections[6] : register(c18);

static const float kPi = 3.14159265;
static const float kMinRoughness = 0.045;
static const float kDielectricReflectance = 0.04;

struct Input {
    float4 uv : TEXCOORD0;
    float3 worldPosition : TEXCOORD1;
    float3 normal : TEXCOORD2;
    float4 tangent : TEXCOORD3;
    float4 colour : TEXCOORD4;
};

// The exact sRGB transfer function (format.md 5.7), the curve the loader
// and the converter convert glTF colours with.
float3 ToLinear(float3 colour) {
    const float3 c = saturate(colour);
    return c <= 0.04045 ? c / 12.92 : pow((c + 0.055) / 1.055, 2.4);
}

float3 ToGamma(float3 colour) {
    const float3 c = saturate(colour);
    return c <= 0.0031308 ? c * 12.92 : 1.055 * pow(c, 1.0 / 2.4) - 0.055;
}

float2 SelectUv(float4 uv, float set) {
    return set > 0.5 ? uv.zw : uv.xy;
}

float Luminance(float3 colour) {
    return dot(colour, float3(0.2126, 0.7152, 0.0722));
}

// The texture frame from screen-space derivatives (Schüler), for geometry
// without a tangent stream; the bitangent runs along -V like glTF's.
float3x3 DerivativeFrame(float3 normal, float3 position, float2 uv) {
    const float3 dp1 = ddx(position);
    const float3 dp2 = ddy(position);
    const float2 duv1 = ddx(uv);
    const float2 duv2 = ddy(uv);
    const float3 dp2perp = cross(dp2, normal);
    const float3 dp1perp = cross(normal, dp1);
    float3 tangent = dp2perp * duv1.x + dp1perp * duv2.x;
    float3 bitangent = -(dp2perp * duv1.y + dp1perp * duv2.y);
    const float scale = rsqrt(max(max(dot(tangent, tangent), dot(bitangent, bitangent)), 1e-20));
    return float3x3(tangent * scale, bitangent * scale, normal);
}

// Normal textures hold X in alpha and Y in green (format.md 13.2); an
// unswizzled texture without alpha reads the same through red x alpha.
float3 SampleNormal(float2 uv) {
    const float4 texel = tex2D(normalMap, uv);
    float2 xy = float2(texel.r * texel.a, texel.g) * 2.0 - 1.0;
    xy *= material.z;
    return float3(xy, sqrt(saturate(1.0 - dot(xy, xy))));
}

// Karis' analytic fit of the split-sum environment BRDF.
float2 EnvironmentBrdf(float roughness, float nDotV) {
    const float4 c0 = float4(-1.0, -0.0275, -0.572, 0.022);
    const float4 c1 = float4(1.0, 0.0425, 1.04, -0.04);
    const float4 r = roughness * c0 + c1;
    const float a004 = min(r.x * r.x, exp2(-9.28 * nDotV)) * r.x + r.y;
    return float2(-1.04, 1.04) * a004 + r.zw;
}

struct Surface {
    float3 normal;
    float3 view;
    float nDotV;
    float3 diffuse;
    float3 f0;
    float alpha2;
};

// Radiance of a game light is its colour times pi, so the Lambert term
// equals the fixed-function albedo x colour x N.L. diffuseWeight 0 leaves only
// the specular lobe.
float3 DirectLight(Surface s, float3 toLight, float3 colour, float diffuseWeight) {
    const float nDotL = saturate(dot(s.normal, toLight));
    const float3 halfway = normalize(s.view + toLight);
    const float nDotH = saturate(dot(s.normal, halfway));
    const float vDotH = saturate(dot(s.view, halfway));
    const float d = nDotH * nDotH * (s.alpha2 - 1.0) + 1.0;
    const float distribution = s.alpha2 / (kPi * d * d);
    const float visibility =
        0.5 / (nDotL * sqrt(s.nDotV * s.nDotV * (1.0 - s.alpha2) + s.alpha2) +
               s.nDotV * sqrt(nDotL * nDotL * (1.0 - s.alpha2) + s.alpha2) + 1e-5);
    const float3 fresnel = s.f0 + (1.0 - s.f0) * pow(1.0 - vDotH, 5.0);
    return (s.diffuse * diffuseWeight + kPi * distribution * visibility * fresnel) * colour * nDotL;
}

// The environment map as a sphere map of the world-space reflection, as the
// game's own reflection textures are drawn: up at the rim, down in the middle.
float3 EnvironmentSample(float3 reflection) {
    const float2 direction = reflection.xy;
    const float lengthXy = length(direction);
    const float2 unit = lengthXy > 1e-5 ? direction / lengthXy : float2(0.0, 0.0);
    const float2 uv = unit * (reflection.z * 0.5 + 0.5) * float2(0.5, -0.5) + 0.5;
    return ToLinear(tex2Dlod(environmentMap, float4(uv, 0.0, 0.0)).rgb);
}

float4 main(Input input) : COLOR {
    const float3x3 derivativeFrame =
        DerivativeFrame(normalize(input.normal), input.worldPosition,
                        SelectUv(input.uv, texCoords.z));

    const float4 base = tex2D(baseColourMap, SelectUv(input.uv, texCoords.x));
    const float3 albedo = ToLinear(base.rgb) * baseColour.rgb;
    const float4 metallicRoughness = tex2D(metallicRoughnessMap, SelectUv(input.uv, texCoords.y));
    const float metallic = saturate(material.x * metallicRoughness.b);
    const float roughness = clamp(material.y * metallicRoughness.g, kMinRoughness, 1.0);
    const float occlusion =
        lerp(1.0, tex2D(occlusionMap, SelectUv(input.uv, texCoords.w)).r, material.w);

    float3 normal = normalize(input.normal);
    if (emissive.w > 0.5) {
        const float3 tangentNormal = SampleNormal(SelectUv(input.uv, texCoords.z));
        float3x3 frame = derivativeFrame;
        if (input.tangent.w != 0.0) {
            const float3 tangent =
                normalize(input.tangent.xyz - normal * dot(normal, input.tangent.xyz));
            frame = float3x3(tangent, cross(normal, tangent) * input.tangent.w, normal);
        }
        normal = normalize(mul(tangentNormal, frame));
    }

    Surface s;
    s.normal = normal;
    s.view = normalize(eye.xyz - input.worldPosition);
    s.nDotV = saturate(dot(normal, s.view)) + 1e-4;
    s.diffuse = albedo * (1.0 - metallic);
    s.f0 = lerp(kDielectricReflectance.xxx, albedo, metallic);
    const float alpha = roughness * roughness;
    s.alpha2 = alpha * alpha;

    const float3 prelight = shading.z > 0.5 ? ToLinear(input.colour.rgb) : float3(0.0, 0.0, 0.0);
    float3 irradiance = ambient.rgb + prelight;
    float sunVisibility = 1.0;
    float sunDiffuse = 1.0;
    if (shading.y < 0.5) {
        irradiance = prelight + ambient.rgb * ambient.w;
        if (shading.z < 0.5 && ambient.w < 0.5) {
            irradiance = float3(1.0, 1.0, 1.0);
        }
        // Prelit geometry has the sun's diffuse light and its shadows baked
        // into the vertex colours, which also say how much of it arrives.
        if (shading.z > 0.5) {
            sunVisibility = saturate(Luminance(prelight) * 2.0);
            sunDiffuse = 0.0;
        }
    }

    float3 colour = s.diffuse * irradiance * occlusion;
    float3 direct = DirectLight(s, sunDirection.xyz, sunColour.rgb, sunDiffuse);
    if (shading.y > 0.5) {
        for (int i = 0; i < 6; ++i) {
            direct += DirectLight(s, lightDirections[i].xyz, lightColours[i].rgb, 1.0);
        }
    }
    colour += direct * sunVisibility;

    const float3 reflection = reflect(-s.view, normal);
    const float3 environment =
        lerp(EnvironmentSample(reflection), ambient.rgb, sqrt(roughness)) * shading.w;
    const float2 brdf = EnvironmentBrdf(roughness, s.nDotV);
    colour += environment * (s.f0 * brdf.x + brdf.y) * occlusion * sunVisibility;

    colour += emissive.rgb *
              ToLinear(tex2D(emissiveMap, SelectUv(input.uv, shading.x)).rgb);

    float3 encoded = ToGamma(colour);
    if (fogColour.w > 0.5) {
        const float depth = dot(input.worldPosition - eye.xyz, cameraForward.xyz);
        const float fog = saturate((fogRange.y - depth) / max(fogRange.y - fogRange.x, 1e-3));
        encoded = lerp(fogColour.rgb, encoded, fog);
    }
    return float4(encoded, base.a * baseColour.a);
}
