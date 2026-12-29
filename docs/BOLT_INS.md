# Bolt-ins

Parts for skyrim-render-core, written against `35a83f4` and not wired in. Each stands alone, so take one at a time. The numbers in the shaders are starting points to tune in game.

| Files | For | Needs |
|---|---|---|
| `MaterialKind.h`, `MaterialKind.cpp` | Texture slot meanings, telling complex material from a plain mask, and spotting the placeholder cube map | Nothing |
| `MaskProbe.h`, `MaskProbe.cpp` | Doing that test on the GPU without waiting | `MaterialKind` |
| `TruePbr.h` | Finding a True PBR material and reading it | Nothing |
| `StudioCube.h`, `StudioCube.cpp` | Something for metal to reflect | Nothing |
| `SurfaceShading.h` | The shader side: True PBR, complex material, and skin shine | Any of the above |
| `KeyShadow.h`, `KeyShadow.cpp` | The key light's shadow, both sides | Nothing |

They compile with the library, but nothing calls them yet, so pictures don't change until one is wired in.

## Materials

**Reading** (`game/src/Capture.cpp`)

- Add a `surface` texture, `truePbr`, `roughnessScale`, and `specularLevel` to `RawMaterial`, and to `Textures` and `Numbers`.
- At the end of `ReadLighting`, call `ReadTruePbr()`. It's already inside `Guarded()` there. If it returns true, `surface` is its `rmaos`.
- Otherwise, with `kModelSpaceNormals` set, `surface` is the material's `specularBackLightingTexture`.

**Decoding** (`src/DecodeMaterial.cpp`)

- Add `surfaceKind`, `surface`, `roughnessScale`, and `specularLevel` to `Material`.
- True PBR: `kTruePbr`. The normal map's alpha isn't shine there, and `specularPower` and `specularScale` aren't what their names say.
- Skin with a `surface`: `kSkin`.
- Environment mask that `MaskProbe` calls complex: `kComplex`.
- Add `surface` to the device check in `Upload()`.

**Drawing** (`src/Renderer.cpp`)

- `surface` goes in slot `t8`. Bind the studio cube map to `t5` for `kTruePbr`, and for `kComplex` where `IsPlaceholderCube()` matches or there's no cube map. A `kComplex` one also needs an `envScale` above 0.
- Leave `useEnv` at 0 for `kTruePbr`, as it does its own reflection.

## Shader

`SURFACE_SHADING` and `KEY_SHADOW_SHADER` go straight after the `Samp` line in `MODEL_SHADER`.

`Params`, in both the shader and `Renderer.cpp`. The last line's padding is used up, then five rows are added:

```hlsl
uint     RollOff;     uint  SurfaceKind; float RoughnessScale; float SpecularLevel;
float4x4 ShadowViewProj;
float    ShadowTexel; float ShadowStrength; uint2 Padding;
```

`ModelPS`, in order:

```hlsl
// Before the studio's lights
float3      base = c.rgb;
SurfaceInfo s    = ReadSurface(base, i.UV, shine);
c.rgb            = s.Albedo;

// After wrap
float arrives = KeyLit(i.World, g * side, key);
keyL *= arrives;
wrap *= arrives;

// In spec:  SpecularPower  ->  SpecularPower * s.Gloss
//           shine          ->  s.Shine

// In place of lit
float3 lit = c.rgb * light * s.Occlusion;
lit += SurfaceKind == 1 ? PbrHighlight(s, n, key, view) * KeyScale * arrives + PbrReflection(s, n, view) : spec.xxx;

// In the UseEnv block, hue and tint read base rather than c.rgb, and after tint:
if (SurfaceKind == 2) tint = ComplexTint(s, tint);
```

With `SurfaceKind` and `ShadowStrength` both 0, it draws exactly as it does now.

## Shadow

- Call `Record()` at the top of `Renderer::Draw`, before its own targets are set. `ShadowStrength` is 0 if it returns false.
- Pass `Scene::meshes` as it is, so hair outside a face-only frame still casts.
- `ViewProj()` is already transposed. `View()` goes in `t9`, and `Sampler()` in `s1`.
- It holds one picture's shadow, so it belongs with a `Surface` rather than the shared `Renderer`.

## StateGuard

It puts back textures `t0` to `t7` and sampler `s0`. Raise that to `t9` and `s1`, and clear the same slots at the end of `Draw`, or the game gets ours left behind.

## Before relying on them

- `TruePbr.h` has only been checked against Community Shaders' source, not a release build. It lists the material's own textures to confirm the layout, and gives up if they don't match.
- A greyscale mask with an alpha is treated as a plain one. PGPatcher would call it complex.
