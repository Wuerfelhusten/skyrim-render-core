#pragma once

namespace render
{
	// Metal, gloss, and skin shine, for ModelPS. What True PBR's channels mean follows Community
	// Shaders (GPL-3.0); the look is this studio's own, in the textures' own space like the rest of it.
	// Goes after MODEL_RESOURCES. Needs from Params: SurfaceKind, RoughnessScale, SpecularLevel, MaskIndex.
	inline constexpr char SURFACE_SHADING[] = R"(
Texture2D        SurfaceMap  : register(t8);
Texture2D<float> MaskAnswers : register(t10);  // MaskProbe's

struct SurfaceInfo
{
    uint   Kind;       // 1 True PBR, 2 complex material, 3 skin, else plain
    float3 Albedo;     // what diffuse light shows
    float3 Specular;   // reflectance seen head on
    float  Roughness;
    float  Metal;
    float  Occlusion;
    float  Shine;      // scales the old highlight
    float  Gloss;      // scales its power
};

SurfaceInfo ReadSurface(float3 colour, float2 uv, float shine)
{
    SurfaceInfo s;
    // One that may be complex is plain unless the probe says it is
    s.Kind      = SurfaceKind == 2 && MaskAnswers.Load(int3(MaskIndex, 0, 0)) < 0.5 ? 0 : SurfaceKind;
    s.Albedo    = colour;
    s.Specular  = 0.04;
    s.Roughness = 0.6;
    s.Metal     = 0.0;
    s.Occlusion = 1.0;
    s.Shine     = shine;
    s.Gloss     = 1.0;
    if (s.Kind == 1) {
        float4 m    = SurfaceMap.Sample(Samp, uv);
        s.Roughness = clamp(m.r * RoughnessScale, 0.05, 1.0);
        s.Metal     = saturate(m.g);
        s.Occlusion = m.b;
        s.Specular  = lerp(saturate(m.a * SpecularLevel).xxx, colour, s.Metal);
        s.Albedo    = colour * (1.0 - s.Metal);
        s.Shine     = 1.0;
    } else if (s.Kind == 2) {
        float4 m = EnvMask.Sample(Samp, uv);
        s.Metal  = saturate(m.b);
        s.Gloss  = m.g;
        s.Shine  = m.g;
        // Some of the colour is kept, as there's only the studio to reflect
        s.Albedo = colour * (1.0 - s.Metal * 0.65);
    } else if (s.Kind == 3) {
        s.Shine = SurfaceMap.Sample(Samp, uv).r;
    }
    return s;
}

// What a complex material's reflection is coloured by: its own colour where it's metal, else nothing
float3 ComplexTint(SurfaceInfo s, float3 metalTint)
{
    return lerp(1.0, metalTint, s.Metal);
}

float3 PbrHighlight(SurfaceInfo s, float3 n, float3 key, float3 view)
{
    float3 h     = normalize(key + view);
    float  a     = s.Roughness * s.Roughness;
    float  nh    = saturate(dot(n, h));
    float  d     = nh * nh * (a * a - 1.0) + 1.0;
    float  peak  = a * a / max(d * d, 1e-4);            // 1 / a^2 at its middle, so capped below
    float3 f     = s.Specular + (1.0 - s.Specular) * pow(1.0 - saturate(dot(h, view)), 5.0);
    return f * min(peak * 0.25, 2.0) * saturate(dot(n, key));
}

float3 PbrReflection(SurfaceInfo s, float3 n, float3 view)
{
    uint width, height, levels;
    EnvMap.GetDimensions(0, width, height, levels);
    float3 r   = reflect(-view, n);
    float3 env = EnvMap.SampleLevel(Samp, float3(r.x, r.z, r.y), s.Roughness * (levels - 1.0)).rgb;
    // Edges reflect more, less so the rougher they are
    float3 f   = s.Specular + (max(1.0 - s.Roughness, s.Specular) - s.Specular) * pow(1.0 - saturate(dot(n, view)), 5.0);
    return env * f * s.Occlusion;
}
)";
}
