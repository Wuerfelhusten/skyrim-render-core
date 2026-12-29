#pragma once

namespace render
{
	// FUCK's shader. Changed: the light's shares and the highlight roll-off come from the
	// constants, and the surfaces of SurfaceShading.h and the shadow of KeyShadow.h are added.
	inline constexpr char MODEL_RESOURCES[] = R"(cbuffer Params : register(b0)
{
    float4x4 ViewProj;
    float3   LightDir;   float Ambient;
    float3   EyePos;     float MaterialAlpha;
    float3   Tint;       float AlphaCutoff;
    uint     UseTexture; uint  UseAlpha; uint UseTint; uint UseFaceTint;
    uint     UseDetail;  uint  UseNormalMap; float SpecularStrength; float SpecularPower;
    float3   Emissive;   float EmissiveStrength;
    float    BackdropLift; uint TwoSided; uint Blended; float AlphaCeiling;
    uint     UseGlow;    uint UseEnv; uint UseEnvMask; float EnvScale;
    uint     UseVertexAlpha; uint UseEffect; uint UsePalette; uint UseFalloff;
    float4   Turn[3];
    float4   EffectColour;
    float4   FalloffData;
    float    EffectScale; float Exposure; float Saturation; float Contrast;
    float4   UVTransform;
    float3   SkinTint;   uint UseSkinTint;
    float    KeyScale;   float FillScale; float TopScale; float RimScale;
    uint     RollOff;    uint  SurfaceKind; float RoughnessScale; float SpecularLevel;
    float4x4 ShadowViewProj;
    float    ShadowTexel; float ShadowStrength; uint MaskIndex; uint Padding;
};
Texture2D    Diffuse   : register(t0);
Texture2D    FaceTint  : register(t1);
Texture2D    Detail    : register(t2);
Texture2D    NormalMap : register(t3);
Texture2D    GlowMap   : register(t4);
TextureCube  EnvMap    : register(t5);
Texture2D    EnvMask   : register(t6);
Texture2D    Palette   : register(t7);
SamplerState Samp      : register(s0);
)";

	// After the resources and what the two others add. In two literals, as MSVC limits the length of one.
	inline constexpr char MODEL_SHADER[] = R"(
struct VS_IN    { float3 Position : POSITION; float2 UV : TEXCOORD0; float3 Normal : NORMAL; float4 Colour : COLOR; };
struct PLAIN_IN { float3 Position : POSITION; float2 UV : TEXCOORD0; float3 Normal : NORMAL; };
struct VS_OUT { float4 Position : SV_Position; float2 UV : TEXCOORD0; float3 Normal : TEXCOORD1; float3 World : TEXCOORD2; float4 Colour : COLOR; };

VS_OUT ModelVS(VS_IN i)
{
    VS_OUT o;
    o.Position = mul(float4(i.Position, 1.0), ViewProj);
    o.UV       = i.UV * UVTransform.zw + UVTransform.xy;
    // Zero kept as zero rather than normalized to NaN, for the pixel shader to take the surface's own instead
    o.Normal   = dot(i.Normal, i.Normal) > 1e-12 ? normalize(i.Normal) : float3(0.0, 0.0, 0.0);
    o.World    = i.Position;
    o.Colour   = i.Colour;
    return o;
}

VS_OUT PlainVS(PLAIN_IN i)
{
    VS_IN full;
    full.Position = i.Position;
    full.UV       = i.UV;
    full.Normal   = i.Normal;
    full.Colour   = 1.0;
    return ModelVS(full);
}

// Highlights rolled off rather than clipped, so a pale tint like white hair keeps its strands
float3 Shoulder(float3 c)
{
    return RollOff ? (c < 0.8 ? c : 0.8 + 0.2 * (1.0 - exp(-(c - 0.8) / 0.2))) : c;
}

// An effect shader's shell, unlit, as the game draws one: its texture times its base colour and scale, or with a palette, the
// colour its texture's green picks along the row its base colour's red picks, and the alpha its texture's alpha picks along the row
// its base colour's alpha picks. Faded by its vertices and by how square on it is to the camera
float4 EffectPS(VS_OUT i)
{
    float4 t = UseTexture ? Diffuse.Sample(Samp, i.UV) : 1.0;
    float4 c = float4(EffectColour.rgb * EffectScale, EffectColour.a) * t;
    if (UsePalette) {
        // Kept off the edges, as the sampler wraps and a palette's two ends are its opposite colours
        c.rgb = EffectScale * Palette.Sample(Samp, clamp(float2(t.g, EffectColour.r), 0.004, 0.996)).rgb;
        c.a   = UsePalette == 2 ? Palette.Sample(Samp, clamp(float2(t.a, EffectColour.a), 0.004, 0.996)).a : c.a;
    }
    c *= i.Colour;
    if (UseFalloff) {
        float d  = dot(i.Normal, i.Normal) > 1e-8 ? abs(dot(normalize(i.Normal), normalize(EyePos - i.World))) : 1.0;
        float k  = abs(FalloffData.y - FalloffData.x) > 0.0001 ? saturate((d - FalloffData.x) / (FalloffData.y - FalloffData.x)) : 0.0;
        c.a     *= lerp(FalloffData.z, FalloffData.w, k);
    }
    float a = saturate(c.a * MaterialAlpha);
    if (a <= AlphaCutoff) discard;
    return float4(saturate(Shoulder(c.rgb)), a);
}

// An eye's reflection, soft: the cube map averaged over a small cone and taken from a blurrier mip, so it reads as a wet sheen and
// a catchlight rather than laying the cube map's own detail over the iris
float3 SoftReflection(float3 r)
{
    float3 a   = normalize(cross(r, abs(r.z) < 0.9 ? float3(0.0, 0.0, 1.0) : float3(1.0, 0.0, 0.0)));
    float3 b   = cross(r, a);
    float3 sum = EnvMap.SampleBias(Samp, float3(r.x, r.z, r.y), 3.0).rgb;
    [unroll] for (int k = 0; k < 8; ++k) {
        float  t = k * 0.7853982;
        float3 d = normalize(r + (a * cos(t) + b * sin(t)) * 0.35);
        sum     += EnvMap.SampleBias(Samp, float3(d.x, d.z, d.y), 3.0).rgb;
    }
    return sum / 9.0;
}

// A tangent space normal map's normal, its frame taken from how the position and UVs change across the pixel, so the meshes need no
// tangents. As the game's lighting shader reads one: green along the UVs' v, and z rebuilt from x and y, as a two channel map has none
float3 TangentNormal(float3 g, float3 p, float2 uv, float3 m, float strength)
{
    float3 dp1  = ddx(p), dp2 = ddy(p);
    float2 duv1 = ddx(uv), duv2 = ddy(uv);
    float3 dp2p = cross(dp2, g), dp1p = cross(g, dp1);
    float3 t    = dp2p * duv1.x + dp1p * duv2.x;
    float3 b    = dp2p * duv1.y + dp1p * duv2.y;
    // Its sign by which way round the pixel's square lies on the surface, so it holds seen from either side and either handedness
    float  s    = dot(dp1, dp2p) < 0.0 ? -1.0 : 1.0;
    float  k    = s * rsqrt(max(max(dot(t, t), dot(b, b)), 1e-20));
    float2 xy   = (m.xy * 2.0 - 1.0) * strength;
    float3 n    = t * k * xy.x + b * k * xy.y + g * sqrt(saturate(1.0 - dot(xy, xy)));
    return dot(n, n) > 1e-8 ? normalize(n) : g;
}

)"
										   R"(float4 ModelPS(VS_OUT i, bool front : SV_IsFrontFace) : SV_Target
{
    if (UseEffect) return EffectPS(i);
    float4 c = UseTexture ? Diffuse.Sample(Samp, i.UV) : float4(0.62, 0.60, 0.56, 1.0);
    float  a = saturate(MaterialAlpha * (UseAlpha ? c.a : 1.0) * (UseVertexAlpha ? i.Colour.a : 1.0));
    if (a <= AlphaCutoff || a >= AlphaCeiling) discard;

    // FaceGen's own blend, a soft light of the tint over the face, scaled by the face's detail
    if (UseFaceTint) {
        float3 t = FaceTint.Sample(Samp, i.UV).rgb;
        float3 d = UseDetail ? 3.984375 * (Detail.Sample(Samp, i.UV).rgb + float3(0.00392156886, 0.0, 0.00392156886)) : 1.0;
        c.rgb    = saturate((c.rgb * c.rgb + 2.0 * t * c.rgb * (1.0 - c.rgb)) * d);
    }
    // Skin's tone the same soft light with one flat colour, as the game's skin shader lays it, so a body meets its face at the neck.
    // Its odd scale is the game's own
    else if (UseSkinTint) {
        c.rgb = saturate(float3(1.01171875, 0.99609375, 1.01171875) * (c.rgb * c.rgb + 2.0 * SkinTint * c.rgb * (1.0 - c.rgb)));
    }
    // Hair takes its tint where its vertices' green says, and everything else its vertex colour, as the game's hair shader does
    c.rgb *= UseTint ? lerp(1.0, Tint, i.Colour.g) : i.Colour.rgb;

    // A one-sided see-through shape's far side left out, as hair's cards and a beard's layers would show their backs through each
    // other. By its normals rather than its winding, which the meshes don't agree on, and a little past edge on, as normals blended
    // across a triangle dip below it at the silhouette. A solid shape's far side is hidden by its near side, so it's kept, as a stray
    // normal would cut a hole in it
    float3 view = normalize(EyePos - i.World);
    if ((Blended || UseAlpha) && !TwoSided && dot(i.Normal, view) < -0.15) discard;

    // A model space normal map, stored as XZY, unless it faces away from the camera where the mesh doesn't. Only a two-sided
    // shape's back is turned to face the camera, else the far side peeping past a silhouette is lit as if facing it
    // Which side is seen by the normals too, not the winding, which the meshes don't agree on: a two-sided hair layer wound the other
    // way was lit from behind, all its strands dark, so a two-sided ponytail base (evg's male one) drew darker than the one-sided
    // female base it matches
    float  side = !TwoSided || dot(i.Normal, view) >= 0.0 ? 1.0 : -1.0;
    // A vertex with no usable normal takes its triangle's, turned to the camera, as a NaN here shaded the pixel black. A shape that
    // came without normals has them made from its posed vertices, so this is only where those cancel out or a caller gave none
    float3 facet = cross(ddx(i.World), ddy(i.World));
    facet        = dot(facet, facet) > 1e-20 ? normalize(facet) : view;
    facet        = dot(facet, view) < 0.0 ? -facet : facet;
    float3 g     = dot(i.Normal, i.Normal) > 1e-8 ? normalize(i.Normal) : facet;
    float3 n    = g * side;
    float  shine = 1.0;
    if (UseNormalMap == 1) {
        float3 m  = NormalMap.Sample(Samp, i.UV).xzy * 2.0 - 1.0;
        float3 mn = normalize(float3(dot(Turn[0].xyz, m), dot(Turn[1].xyz, m), dot(Turn[2].xyz, m)));
        n         = dot(mn, view) < -0.2 ? n : mn;
    } else if (UseNormalMap == 2) {
        // Shaped on the mesh's own side, then turned with it, as a leaf's back is the front's relief seen from behind. Where it shines
        // is in its alpha, as the game's specular takes it
        float4 m  = NormalMap.Sample(Samp, i.UV);
        // Hair's a touch flatter, as each strand's map curls it right round and the soft light below only wraps so far
        float3 mn = TangentNormal(g, i.World, i.UV, m.xyz, UseTint ? 0.75 : 1.0) * side;
        n         = dot(mn, view) < -0.2 ? n : mn;
        shine     = m.a;
    }
    // What the surface is made of: metal shows no diffuse of its own
    float3      base = c.rgb;
    SurfaceInfo s    = ReadSurface(base, i.UV, shine);
    c.rgb            = s.Albedo;
    // A studio's key, fill, top, and rim, as Fitting Room's cards have always been lit
    float3 key   = normalize(LightDir);
    float3 fill  = normalize(float3(-key.x * 0.75, key.y * 0.25, key.z * 0.55 + 0.25));
    float3 rimD  = normalize(float3(0.46, -0.36, 0.72));
    float  keyL  = saturate(dot(n, key));
    // Hair takes the light round its strands, as the game's hair shader softens it, so a normal-mapped strand's far half isn't dark
    float  wrap  = UseTint ? saturate(dot(n, key) * 0.5 + 0.5) : saturate(dot(n, key) * 0.65 + 0.35);
    float  arrives = KeyLit(i.World, g * side, key);
    keyL *= arrives;
    wrap *= arrives;
    float  top   = saturate(n.z * 0.5 + 0.5);
    float  spec  = pow(saturate(dot(n, normalize(key + view))), max(SpecularPower * s.Gloss, 8.0)) * SpecularStrength * s.Shine * (0.35 + keyL * 0.65);
    float  rim   = pow(1.0 - saturate(dot(n, view)), 2.2) * RimScale * saturate(dot(n, rimD) * 0.55 + 0.45);
    float  light = Ambient + wrap * KeyScale + saturate(dot(n, fill)) * FillScale + top * TopScale + rim;
    float3 lit   = c.rgb * light * s.Occlusion;
    lit         += s.Kind == 1 ? PbrHighlight(s, n, key, view) * KeyScale * arrives + PbrReflection(s, n, view) : spec.xxx;
    // A cube map reflected where its mask says (1 its red, 2 its alpha, a normal map's gloss), and lit as the surface is, as the
    // game's environment shader does. Tinted mostly by the surface's own colour and a little by its hue, as metal colours what it
    // reflects, so bronze or rusted steel doesn't turn to chrome, and dark metal reflects darkly. The world's +Z up is the cube's +Y
    if (UseEnv) {
        float3 r    = reflect(-view, n);
        float4 mask = UseEnvMask ? EnvMask.Sample(Samp, i.UV) : 1.0;
        float  m    = UseEnvMask == 2 ? mask.a : mask.r;
        float3 hue  = base / max(max(base.r, max(base.g, base.b)), 0.05);
        // An eye's cornea reflects untinted, softly and faintly, so the iris under it still reads. Metal's raised, as the studio's
        // cube maps are dim and a small card's shine was lost
        float3 tint = UseEnv == 2 ? 0.45 : lerp(base, hue, 0.3) * 1.7;
        if (s.Kind == 2) tint = ComplexTint(s, tint);
        float3 env  = UseEnv == 2 ? SoftReflection(r) : EnvMap.Sample(Samp, float3(r.x, r.z, r.y)).rgb;
        lit        += env * tint * m * EnvScale * saturate(light);
    }
    // A glow map lights only where it says, as the game's does, e.g. a Daedric blade's veins
    lit        += saturate(Emissive) * EmissiveStrength * (UseGlow ? GlowMap.Sample(Samp, i.UV).rgb : 1.0);
    float3 o = (lit * 0.96 + c.rgb * 0.04) * Exposure;
    o        = Shoulder(o);
    // The caller's grade, richer colour and deeper shade, about the mid tones, as a studio print would be
    o        = lerp(dot(o, float3(0.2126, 0.7152, 0.0722)).xxx, o, Saturation);
    o        = (o - 0.45) * Contrast + 0.45;
    // Solid unless blended, as a cut shape's soft alpha would otherwise leave holes in the picture
    return float4(saturate(o), Blended ? a : 1.0);
}

struct BG_OUT { float4 Position : SV_Position; float2 UV : TEXCOORD0; };
BG_OUT BackdropVS(uint id : SV_VertexID)
{
    float2 p[3] = { float2(-1, -1), float2(-1, 3), float2(3, -1) };
    BG_OUT o;
    o.Position = float4(p[id], 0, 1);
    o.UV       = p[id] * float2(0.5, -0.5) + 0.5;
    return o;
}
float4 BackdropPS(BG_OUT i) : SV_Target
{
    float  vignette = smoothstep(1.28, 0.20, length((i.UV * 2.0 - 1.0) * float2(0.78, 1.08)));
    float3 c        = lerp(float3(0.066, 0.072, 0.086), float3(0.030, 0.033, 0.040), i.UV.y);
    c              += vignette * 0.035 + smoothstep(0.52, 1.0, i.UV.y) * 0.025;
    c              *= 0.90 + vignette * 0.10;
    return float4(saturate(c + BackdropLift), 1.0);
}
)";
}
