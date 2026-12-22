// Verbatim lines 13-68, 282-404 and 856-1581 of upstream/fuck/ModelRender.cpp.
		struct Vertex
		{
			float px, py, pz;
			float u, v;
			float nx, ny, nz;
			float r = 1.0f, g = 1.0f, b = 1.0f, a = 1.0f;  // the vertex colour, which hair takes its tint by
		};

		struct Mesh
		{
			ComPtr<ID3D11Buffer>             vertexBuffer;
			ComPtr<ID3D11Buffer>             indexBuffer;
			ComPtr<ID3D11ShaderResourceView> diffuse;
			ComPtr<ID3D11ShaderResourceView> faceTint;                  // FaceGen's tint texture, laid over the face's own
			ComPtr<ID3D11ShaderResourceView> detail;                    // FaceGen's detail texture, which the tinted face is scaled by
			ComPtr<ID3D11ShaderResourceView> normalMap;                 // a model space one, as a head's is, turned into the model's by normalTurn,
			bool                             tangentNormals   = false;  // or a tangent space one, shaped by the UVs, as an item's is
			std::array<float, 4>             uvTransform{ 0.0f, 0.0f, 1.0f, 1.0f };  // the material's offset then scale
			bool                             envUntinted      = false;  // reflects as glass, e.g. an eye's cornea
			ComPtr<ID3D11ShaderResourceView> glow;                      // where it glows, lit by its emissive colour
			ComPtr<ID3D11ShaderResourceView> envMap;                    // a cube map it reflects, as metal does
			ComPtr<ID3D11ShaderResourceView> envMask;                   // where it reflects, else everywhere
			bool                             envMaskInAlpha   = false;  // in its alpha, e.g. a normal map's gloss, rather than its red
			float                            envScale         = 0.0f;
			std::array<float, 9>             normalTurn{ 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f };
			bool                             faceGen          = false;
			bool                             plain            = false;  // a caller's own, without vertex colours
			float                            specularStrength = 0.10f;
			float                            specularPower    = 42.0f;
			std::array<float, 3>             emissive{};
			float                            emissiveStrength = 0.0f;
			std::uint32_t                    indexCount       = 0;
			std::array<float, 3>             tint{ 1.0f, 1.0f, 1.0f };  // hair's tint colour
			bool                             hasTint          = false;
			bool                             useAlpha         = false;
			bool                             blendAlpha       = false;
			bool                             split            = false;  // blended but cut too, so drawn solid where strong and blended where faint
			float                            alpha            = 1.0f;
			float                            cutoff           = 0.0f;
			std::array<float, 3>             min{};
			std::array<float, 3>             max{};
			bool                             hasBounds        = false;
			bool                             twoSided         = true;   // drawn from behind too, else only its side facing the camera
			bool                             vertexAlpha      = false;  // its vertex colours' alpha fades it too
			bool                             effect           = false;  // drawn unlit, as an effect shader's glowing shell
			bool                             windingFront     = false;  // its winding agrees with its normals, so a one-sided one is culled by it
			std::array<float, 4>             effectColour{ 1.0f, 1.0f, 1.0f, 1.0f };
			float                            effectScale      = 1.0f;
			ComPtr<ID3D11ShaderResourceView> palette;                   // what the diffuse's green picks its colour from
			bool                             paletteAlpha     = false;
			bool                             falloff          = false;
			std::array<float, 4>             falloffData{ 1.0f, 0.0f, 1.0f, 1.0f };  // the two cosines, then the opacity at each
			bool                             additive         = false;
			bool                             skinTint         = false;  // skin, its tone soft-lit over its diffuse
			std::array<float, 3>             skinTintColour{ 1.0f, 1.0f, 1.0f };
		};

		// Smooth normals made from the vertices as posed, for vertices that came with none. A head with a model space normal map can
		// store none at all, and its fallback normal was then normalize(0), a NaN the shader drew black. Turned by the shape's winding,
		// the side the game draws. Copies of a vertex at one place are shared, as skin partitions and UV seams split them, unless their
		// stored normals disagree, as a card's two faces at one place do. A shape's stored normals are left as they are, as hair's are
		// shaped by hand
		void FillMissingNormals(std::vector<Vertex>& a_vertices, const std::vector<std::uint32_t>& a_indices)
		{
			const auto missing = [](const Vertex& a_v) { return a_v.nx == 0.0f && a_v.ny == 0.0f && a_v.nz == 0.0f; };
			if (std::ranges::none_of(a_vertices, missing))
				return;

			// One slot a place, by its position to a thousandth of a unit, split where stored normals face apart
			struct Slot
			{
				float         nx, ny, nz;
				std::uint32_t next;  // the next slot at the same place, or ~0u
			};
			std::vector<Slot>                                slots;
			std::unordered_map<std::uint64_t, std::uint32_t> firstAt;
			std::vector<std::uint32_t>                       slotOf(a_vertices.size());
			slots.reserve(a_vertices.size());
			firstAt.reserve(a_vertices.size());
			const auto key = [](const Vertex& a_v) {
				const auto q = [](float f) { return static_cast<std::uint64_t>(static_cast<std::int64_t>(std::llround(f * 1000.0f)) & 0x1FFFFF); };
				return q(a_v.px) | (q(a_v.py) << 21) | (q(a_v.pz) << 42);
			};
			for (std::size_t i = 0; i < a_vertices.size(); ++i) {
				const auto& v     = a_vertices[i];
				const auto  fresh = static_cast<std::uint32_t>(slots.size());
				auto [it, added]  = firstAt.try_emplace(key(v), fresh);
				std::uint32_t at  = it->second;
				if (!added) {
					// Joined to the first slot here whose stored normal agrees, a vertex without one joining the first
					std::uint32_t prev = ~0u;
					for (; at != ~0u; prev = at, at = slots[at].next) {
						const auto& s = slots[at];
						if (missing(v) || (s.nx == 0.0f && s.ny == 0.0f && s.nz == 0.0f) || v.nx * s.nx + v.ny * s.ny + v.nz * s.nz > 0.5f)
							break;
					}
					if (at == ~0u) {
						slots[prev].next = fresh;
						at               = fresh;
					}
				}
				if (at == fresh)
					slots.push_back({ v.nx, v.ny, v.nz, ~0u });
				slotOf[i] = at;
			}

			// Each triangle's normal by its winding, its length twice its area, so bigger triangles count for more
			std::vector<DirectX::XMFLOAT3> sums(slots.size(), DirectX::XMFLOAT3{ 0.0f, 0.0f, 0.0f });
			for (std::size_t t = 0; t + 2 < a_indices.size(); t += 3) {
				const auto ia = a_indices[t], ib = a_indices[t + 1], ic = a_indices[t + 2];
				if (ia >= a_vertices.size() || ib >= a_vertices.size() || ic >= a_vertices.size())
					continue;
				const auto& a  = a_vertices[ia];
				const auto& b  = a_vertices[ib];
				const auto& c  = a_vertices[ic];
				const float ex = b.px - a.px, ey = b.py - a.py, ez = b.pz - a.pz;
				const float fx = c.px - a.px, fy = c.py - a.py, fz = c.pz - a.pz;
				const float nx = ey * fz - ez * fy, ny = ez * fx - ex * fz, nz = ex * fy - ey * fx;
				for (const auto i : { ia, ib, ic }) {
					auto& sum = sums[slotOf[i]];
					sum.x += nx, sum.y += ny, sum.z += nz;
				}
			}
			for (std::size_t i = 0; i < a_vertices.size(); ++i) {
				auto& v = a_vertices[i];
				if (!missing(v))
					continue;
				const auto& sum = sums[slotOf[i]];
				const float len = std::sqrt(sum.x * sum.x + sum.y * sum.y + sum.z * sum.z);
				// Left at zero where its triangles cancel out or have no area, which the shader then takes from the surface
				if (len > 1e-12f)
					v.nx = sum.x / len, v.ny = sum.y / len, v.nz = sum.z / len;
			}
		}

		// Whether a shape's stored normals face the way its triangles are wound, nearly everywhere, so its winding can be trusted to
		// say which side is its front, as the game takes it. Not for a shape that stores none, or whose export disagrees with itself
		bool WindingMatchesNormals(const std::vector<Vertex>& a_vertices, const std::vector<std::uint32_t>& a_indices)
		{
			std::size_t judged = 0, agree = 0;
			for (std::size_t t = 0; t + 2 < a_indices.size(); t += 3) {
				const auto ia = a_indices[t], ib = a_indices[t + 1], ic = a_indices[t + 2];
				if (ia >= a_vertices.size() || ib >= a_vertices.size() || ic >= a_vertices.size())
					continue;
				const auto& a  = a_vertices[ia];
				const auto& b  = a_vertices[ib];
				const auto& c  = a_vertices[ic];
				const float ex = b.px - a.px, ey = b.py - a.py, ez = b.pz - a.pz;
				const float fx = c.px - a.px, fy = c.py - a.py, fz = c.pz - a.pz;
				const float d  = (ey * fz - ez * fy) * (a.nx + b.nx + c.nx) + (ez * fx - ex * fz) * (a.ny + b.ny + c.ny) +
				                 (ex * fy - ey * fx) * (a.nz + b.nz + c.nz);
				if (d == 0.0f)
					continue;
				++judged;
				agree += d > 0.0f;
			}
			return judged > 0 && agree * 10 >= judged * 9;
		}

		bool Upload(ID3D11Device* a_device, std::vector<Vertex>& a_vertices, const std::vector<std::uint32_t>& a_indices, Mesh& a_out)
		{
			if (a_vertices.empty() || a_indices.empty())
				return false;
			a_out.windingFront = WindingMatchesNormals(a_vertices, a_indices);
			FillMissingNormals(a_vertices, a_indices);

			D3D11_BUFFER_DESC      desc{ static_cast<UINT>(a_vertices.size() * sizeof(Vertex)), D3D11_USAGE_DEFAULT, D3D11_BIND_VERTEX_BUFFER };
			D3D11_SUBRESOURCE_DATA data{ a_vertices.data() };
			if (FAILED(a_device->CreateBuffer(&desc, &data, a_out.vertexBuffer.GetAddressOf())))
				return false;

			desc = { static_cast<UINT>(a_indices.size() * sizeof(std::uint32_t)), D3D11_USAGE_DEFAULT, D3D11_BIND_INDEX_BUFFER };
			data = { a_indices.data() };
			if (FAILED(a_device->CreateBuffer(&desc, &data, a_out.indexBuffer.GetAddressOf())))
				return false;
			a_out.indexCount = static_cast<std::uint32_t>(a_indices.size());
			return true;
		}

		// A skinned shape keeps a CPU copy of its vertices in its skin partition, which a head's are read from. Each vertex is posed

		// ---- the drawing -------------------------------------------------

		struct Params
		{
			DirectX::XMFLOAT4X4 viewProj;
			DirectX::XMFLOAT3   lightDir;
			float               ambient          = 0.36f;
			DirectX::XMFLOAT3   eyePos;
			float               alpha            = 1.0f;
			DirectX::XMFLOAT3   tint{ 1.0f, 1.0f, 1.0f };
			float               cutoff           = 0.0f;
			std::uint32_t       useTexture       = 0;
			std::uint32_t       useAlpha         = 0;
			std::uint32_t       useTint          = 0;
			std::uint32_t       useFaceTint      = 0;
			std::uint32_t       useDetail        = 0;
			std::uint32_t       useNormalMap     = 0;     // 1 model space, 2 tangent space
			float               specularStrength = 0.10f;
			float               specularPower    = 42.0f;
			DirectX::XMFLOAT3   emissive{};
			float               emissiveStrength = 0.0f;
			float               backdropLift     = 0.0f;
			std::uint32_t       twoSided         = 1;
			std::uint32_t       blended          = 0;
			float               ceiling          = 2.0f;  // alpha at or over this isn't drawn
			std::uint32_t       useGlow          = 0;
			std::uint32_t       useEnv           = 0;     // 1 tinted by its surface, 2 untinted
			std::uint32_t       useEnvMask       = 0;
			float               envScale         = 0.0f;
			std::uint32_t       useVertexAlpha   = 0;
			std::uint32_t       useEffect        = 0;
			std::uint32_t       usePalette       = 0;     // 1 its colour, 2 its alpha too
			std::uint32_t       useFalloff       = 0;
			DirectX::XMFLOAT4   turn[3]{};                // a model space normal map's rows into the model's space
			DirectX::XMFLOAT4   effectColour{ 1.0f, 1.0f, 1.0f, 1.0f };
			DirectX::XMFLOAT4   falloffData{ 1.0f, 0.0f, 1.0f, 1.0f };
			float               effectScale      = 1.0f;
			float               exposure         = 1.0f;
			float               saturation       = 1.0f;
			float               contrast         = 1.0f;
			DirectX::XMFLOAT4   uvTransform{ 0.0f, 0.0f, 1.0f, 1.0f };  // offset, then scale
			DirectX::XMFLOAT3   skinTint{ 1.0f, 1.0f, 1.0f };
			std::uint32_t       useSkinTint      = 0;
		};
		static_assert(sizeof(Params) % 16 == 0);

		constexpr char kShader[] = R"(
cbuffer Params : register(b0)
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
    float3 o = c.rgb < 0.8 ? c.rgb : 0.8 + 0.2 * (1.0 - exp(-(c.rgb - 0.8) / 0.2));
    return float4(saturate(o), a);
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

float4 ModelPS(VS_OUT i, bool front : SV_IsFrontFace) : SV_Target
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
    // A studio's key, fill, top, and rim, as Fitting Room's cards have always been lit
    float3 key   = normalize(LightDir);
    float3 fill  = normalize(float3(-key.x * 0.75, key.y * 0.25, key.z * 0.55 + 0.25));
    float3 rimD  = normalize(float3(0.46, -0.36, 0.72));
    float  keyL  = saturate(dot(n, key));
    // Hair takes the light round its strands, as the game's hair shader softens it, so a normal-mapped strand's far half isn't dark
    float  wrap  = UseTint ? saturate(dot(n, key) * 0.5 + 0.5) : saturate(dot(n, key) * 0.65 + 0.35);
    float  top   = saturate(n.z * 0.5 + 0.5);
    float  spec  = pow(saturate(dot(n, normalize(key + view))), max(SpecularPower, 8.0)) * SpecularStrength * shine * (0.35 + keyL * 0.65);
    float  rim   = pow(1.0 - saturate(dot(n, view)), 2.2) * 0.12 * saturate(dot(n, rimD) * 0.55 + 0.45);
    float  light = Ambient + wrap * 0.56 + saturate(dot(n, fill)) * 0.30 + top * 0.08 + rim;
    float3 lit   = c.rgb * light + spec;
    // A cube map reflected where its mask says (1 its red, 2 its alpha, a normal map's gloss), and lit as the surface is, as the
    // game's environment shader does. Tinted mostly by the surface's own colour and a little by its hue, as metal colours what it
    // reflects, so bronze or rusted steel doesn't turn to chrome, and dark metal reflects darkly. The world's +Z up is the cube's +Y
    if (UseEnv) {
        float3 r    = reflect(-view, n);
        float4 mask = UseEnvMask ? EnvMask.Sample(Samp, i.UV) : 1.0;
        float  m    = UseEnvMask == 2 ? mask.a : mask.r;
        float3 hue  = c.rgb / max(max(c.r, max(c.g, c.b)), 0.05);
        // An eye's cornea reflects untinted, softly and faintly, so the iris under it still reads. Metal's raised, as the studio's
        // cube maps are dim and a small card's shine was lost
        float3 tint = UseEnv == 2 ? 0.45 : lerp(c.rgb, hue, 0.3) * 1.7;
        float3 env  = UseEnv == 2 ? SoftReflection(r) : EnvMap.Sample(Samp, float3(r.x, r.z, r.y)).rgb;
        lit        += env * tint * m * EnvScale * saturate(light);
    }
    // A glow map lights only where it says, as the game's does, e.g. a Daedric blade's veins
    lit        += saturate(Emissive) * EmissiveStrength * (UseGlow ? GlowMap.Sample(Samp, i.UV).rgb : 1.0);
    // Highlights rolled off rather than clipped, so a pale tint like white hair keeps its strands
    float3 o = (lit * 0.96 + c.rgb * 0.04) * Exposure;
    o        = o < 0.8 ? o : 0.8 + 0.2 * (1.0 - exp(-(o - 0.8) / 0.2));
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

		struct Pipeline
		{
			ComPtr<ID3D11VertexShader>      vs, plainVs, bgVs;
			ComPtr<ID3D11PixelShader>       ps, bgPs;
			ComPtr<ID3D11InputLayout>       layout, plainLayout;
			ComPtr<ID3D11Buffer>            params;
			ComPtr<ID3D11RasterizerState>   raster, rasterCullBack;
			ComPtr<ID3D11BlendState>        opaque, blend, additive;
			ComPtr<ID3D11DepthStencilState> depthWrite, depthTest, depthOff;
			ComPtr<ID3D11SamplerState>      sampler;
			bool                            failed = false;
		};
		Pipeline g_pipe;

		// One set of targets a size, kept for the next picture that size, as portraits and cards each come in their own
		struct Targets
		{
			ComPtr<ID3D11Texture2D>        colour, depth, staging;
			ComPtr<ID3D11RenderTargetView> rtv;
			ComPtr<ID3D11DepthStencilView> dsv;
			std::uint32_t                  size = 0;
		};
		constexpr std::size_t kTargetSizesKept = 3;
		std::vector<Targets>  g_targets;  // the most recently used last

		ComPtr<ID3DBlob> Compile(const char* a_entry, const char* a_profile)
		{
			ComPtr<ID3DBlob> code, errors;
			if (FAILED(::D3DCompile(kShader, sizeof(kShader) - 1, "FUCKModelRender", nullptr, nullptr, a_entry, a_profile, 0, 0, code.GetAddressOf(), errors.GetAddressOf()))) {
				logger::error("RenderModel: the {} shader didn't compile: {}", a_entry, errors ? static_cast<const char*>(errors->GetBufferPointer()) : "");
				return nullptr;
			}
			return code;
		}

		// Made once, and given up on for the session if it fails, so a broken setup doesn't retry every frame
		bool EnsurePipeline(ID3D11Device* a_device)
		{
			auto& p = g_pipe;
			if (p.vs || p.failed)
				return !p.failed;
			p.failed = true;

			auto vs = Compile("ModelVS", "vs_5_0"), plainVs = Compile("PlainVS", "vs_5_0"), ps = Compile("ModelPS", "ps_5_0");
			auto bgVs = Compile("BackdropVS", "vs_5_0"), bgPs = Compile("BackdropPS", "ps_5_0");
			if (!vs || !plainVs || !ps || !bgVs || !bgPs)
				return false;

			const D3D11_INPUT_ELEMENT_DESC layout[] = {
				{ "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
				{ "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0 },
				{ "NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 20, D3D11_INPUT_PER_VERTEX_DATA, 0 },
				{ "COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 32, D3D11_INPUT_PER_VERTEX_DATA, 0 },
			};
			if (FAILED(a_device->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, p.vs.GetAddressOf())) ||
				FAILED(a_device->CreatePixelShader(ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, p.ps.GetAddressOf())) ||
				FAILED(a_device->CreateVertexShader(bgVs->GetBufferPointer(), bgVs->GetBufferSize(), nullptr, p.bgVs.GetAddressOf())) ||
				FAILED(a_device->CreatePixelShader(bgPs->GetBufferPointer(), bgPs->GetBufferSize(), nullptr, p.bgPs.GetAddressOf())) ||
				FAILED(a_device->CreateInputLayout(layout, 4, vs->GetBufferPointer(), vs->GetBufferSize(), p.layout.GetAddressOf())) ||
				FAILED(a_device->CreateVertexShader(plainVs->GetBufferPointer(), plainVs->GetBufferSize(), nullptr, p.plainVs.GetAddressOf())) ||
				FAILED(a_device->CreateInputLayout(layout, 3, plainVs->GetBufferPointer(), plainVs->GetBufferSize(), p.plainLayout.GetAddressOf())))
				return false;

			D3D11_BUFFER_DESC cb{ sizeof(Params), D3D11_USAGE_DYNAMIC, D3D11_BIND_CONSTANT_BUFFER, D3D11_CPU_ACCESS_WRITE };
			if (FAILED(a_device->CreateBuffer(&cb, nullptr, p.params.GetAddressOf())))
				return false;

			// Both sides, as plenty of meshes are single-sided
			D3D11_RASTERIZER_DESC rs{ D3D11_FILL_SOLID, D3D11_CULL_NONE };
			rs.DepthClipEnable = TRUE;
			if (FAILED(a_device->CreateRasterizerState(&rs, p.raster.GetAddressOf())))
				return false;
			// One-sided shapes culled by their winding, as the game culls them, keeping the side a triangle's (b - a) x (c - a) faces,
			// the side its exported normals face. With Frame's right-handed view and projection that side reaches the target wound
			// counter-clockwise, which D3D counts as the back with FrontCounterClockwise off, so it's the front that's culled here: culling
			// the back left only hair's insides, no eyes, and the nose. An open one-sided shape's far side isn't hidden by its near side
			// as a solid's is: ErinRace's anime nose is a patch facing into the head just under the skin, and where a strong nose slider
			// pushed it through, its far side drew as black holes the game never shows
			rs.CullMode = D3D11_CULL_FRONT;
			if (FAILED(a_device->CreateRasterizerState(&rs, p.rasterCullBack.GetAddressOf())))
				return false;

			D3D11_BLEND_DESC bd{};
			bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
			if (FAILED(a_device->CreateBlendState(&bd, p.opaque.GetAddressOf())))
				return false;
			auto& rt          = bd.RenderTarget[0];
			rt.BlendEnable    = TRUE;
			rt.SrcBlend       = D3D11_BLEND_SRC_ALPHA;
			rt.DestBlend      = D3D11_BLEND_INV_SRC_ALPHA;
			rt.BlendOp        = D3D11_BLEND_OP_ADD;
			rt.SrcBlendAlpha  = D3D11_BLEND_ONE;
			rt.DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
			rt.BlendOpAlpha   = D3D11_BLEND_OP_ADD;
			if (FAILED(a_device->CreateBlendState(&bd, p.blend.GetAddressOf())))
				return false;
			rt.DestBlend      = D3D11_BLEND_ONE;
			rt.DestBlendAlpha = D3D11_BLEND_ONE;
			if (FAILED(a_device->CreateBlendState(&bd, p.additive.GetAddressOf())))
				return false;

			D3D11_DEPTH_STENCIL_DESC ds{ TRUE, D3D11_DEPTH_WRITE_MASK_ALL, D3D11_COMPARISON_LESS_EQUAL };
			if (FAILED(a_device->CreateDepthStencilState(&ds, p.depthWrite.GetAddressOf())))
				return false;
			ds.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
			if (FAILED(a_device->CreateDepthStencilState(&ds, p.depthTest.GetAddressOf())))
				return false;
			ds.DepthEnable = FALSE;
			if (FAILED(a_device->CreateDepthStencilState(&ds, p.depthOff.GetAddressOf())))
				return false;

			D3D11_SAMPLER_DESC sd{ D3D11_FILTER_MIN_MAG_MIP_LINEAR, D3D11_TEXTURE_ADDRESS_WRAP, D3D11_TEXTURE_ADDRESS_WRAP, D3D11_TEXTURE_ADDRESS_WRAP };
			sd.MaxLOD = D3D11_FLOAT32_MAX;
			if (FAILED(a_device->CreateSamplerState(&sd, p.sampler.GetAddressOf())))
				return false;

			p.failed = false;
			return true;
		}

		Targets* EnsureTargets(ID3D11Device* a_device, std::uint32_t a_size)
		{
			if (const auto it = std::ranges::find(g_targets, a_size, &Targets::size); it != g_targets.end()) {
				std::rotate(it, it + 1, g_targets.end());
				return &g_targets.back();
			}

			Targets t;
			D3D11_TEXTURE2D_DESC desc{ a_size, a_size, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, { 1, 0 }, D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET };
			if (FAILED(a_device->CreateTexture2D(&desc, nullptr, t.colour.GetAddressOf())) || FAILED(a_device->CreateRenderTargetView(t.colour.Get(), nullptr, t.rtv.GetAddressOf())))
				return nullptr;
			auto depth      = desc;
			depth.Format    = DXGI_FORMAT_D24_UNORM_S8_UINT;
			depth.BindFlags = D3D11_BIND_DEPTH_STENCIL;
			if (FAILED(a_device->CreateTexture2D(&depth, nullptr, t.depth.GetAddressOf())) || FAILED(a_device->CreateDepthStencilView(t.depth.Get(), nullptr, t.dsv.GetAddressOf())))
				return nullptr;
			auto staging           = desc;
			staging.Usage          = D3D11_USAGE_STAGING;
			staging.BindFlags      = 0;
			staging.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
			if (FAILED(a_device->CreateTexture2D(&staging, nullptr, t.staging.GetAddressOf())))
				return nullptr;
			t.size = a_size;

			if (g_targets.size() >= kTargetSizesKept)
				g_targets.erase(g_targets.begin());
			g_targets.push_back(std::move(t));
			return &g_targets.back();
		}

		// The game's pipeline as it was, put back after, every reference it handed over let go
		struct StateGuard
		{
			// Every target, as a caller mid-frame may have the game's several bound at once
			ID3D11RenderTargetView*   rtvs[D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT]{};
			ID3D11DepthStencilView*   dsv = nullptr;
			D3D11_VIEWPORT            viewports[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE]{};
			UINT                      viewportCount = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
			ID3D11VertexShader*       vs            = nullptr;
			ID3D11PixelShader*        ps            = nullptr;
			ID3D11GeometryShader*     gs            = nullptr;
			ID3D11HullShader*         hs            = nullptr;
			ID3D11DomainShader*       ds            = nullptr;
			ID3D11InputLayout*        layout        = nullptr;
			D3D11_PRIMITIVE_TOPOLOGY  topology{};
			ID3D11RasterizerState*    raster = nullptr;
			ID3D11BlendState*         blend  = nullptr;
			float                     blendFactor[4]{};
			UINT                      sampleMask = 0;
			ID3D11DepthStencilState*  depth      = nullptr;
			UINT                      stencilRef = 0;
			ID3D11Buffer*             vb         = nullptr;
			UINT                      stride = 0, offset = 0;
			ID3D11Buffer*             ib = nullptr;
			DXGI_FORMAT               ibFormat{};
			UINT                      ibOffset = 0;
			ID3D11Buffer*             vsCb     = nullptr;
			ID3D11Buffer*             psCb     = nullptr;
			ID3D11SamplerState*       sampler  = nullptr;
			ID3D11ShaderResourceView* srvs[8]{};

			explicit StateGuard(ID3D11DeviceContext* a_ctx) :
				ctx(a_ctx)
			{
				ctx->OMGetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, rtvs, &dsv);
				ctx->RSGetViewports(&viewportCount, viewports);
				ctx->VSGetShader(&vs, nullptr, nullptr);
				ctx->PSGetShader(&ps, nullptr, nullptr);
				ctx->GSGetShader(&gs, nullptr, nullptr);
				ctx->HSGetShader(&hs, nullptr, nullptr);
				ctx->DSGetShader(&ds, nullptr, nullptr);
				ctx->IAGetInputLayout(&layout);
				ctx->IAGetPrimitiveTopology(&topology);
				ctx->RSGetState(&raster);
				ctx->OMGetBlendState(&blend, blendFactor, &sampleMask);
				ctx->OMGetDepthStencilState(&depth, &stencilRef);
				ctx->IAGetVertexBuffers(0, 1, &vb, &stride, &offset);
				ctx->IAGetIndexBuffer(&ib, &ibFormat, &ibOffset);
				ctx->VSGetConstantBuffers(0, 1, &vsCb);
				ctx->PSGetConstantBuffers(0, 1, &psCb);
				ctx->PSGetSamplers(0, 1, &sampler);
				ctx->PSGetShaderResources(0, 8, srvs);
			}

			~StateGuard()
			{
				ctx->OMSetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, rtvs, dsv);
				ctx->RSSetViewports(viewportCount, viewports);
				ctx->VSSetShader(vs, nullptr, 0);
				ctx->PSSetShader(ps, nullptr, 0);
				ctx->GSSetShader(gs, nullptr, 0);
				ctx->HSSetShader(hs, nullptr, 0);
				ctx->DSSetShader(ds, nullptr, 0);
				ctx->IASetInputLayout(layout);
				ctx->IASetPrimitiveTopology(topology);
				ctx->RSSetState(raster);
				ctx->OMSetBlendState(blend, blendFactor, sampleMask);
				ctx->OMSetDepthStencilState(depth, stencilRef);
				ctx->IASetVertexBuffers(0, 1, &vb, &stride, &offset);
				ctx->IASetIndexBuffer(ib, ibFormat, ibOffset);
				ctx->VSSetConstantBuffers(0, 1, &vsCb);
				ctx->PSSetConstantBuffers(0, 1, &psCb);
				ctx->PSSetSamplers(0, 1, &sampler);
				ctx->PSSetShaderResources(0, 8, srvs);

				for (auto* r : rtvs) {
					if (r)
						r->Release();
				}
				IUnknown* held[] = { dsv, vs, ps, gs, hs, ds, layout, raster, blend, depth, vb, ib, vsCb, psCb, sampler, srvs[0], srvs[1], srvs[2], srvs[3], srvs[4], srvs[5], srvs[6], srvs[7] };
				for (auto* h : held) {
					if (h)
						h->Release();
				}
			}

			ID3D11DeviceContext* ctx;
		};

		// Front on, as an actor faces down +y, the whole model's bounds in view, or only the face's when asked and there is one
		void Frame(const std::vector<Mesh>& a_meshes, const Request& a_request, Params& a_out)
		{
			const bool faceOnly = a_request.frameFace && std::ranges::any_of(a_meshes, [](const Mesh& a_mesh) { return a_mesh.faceGen && a_mesh.hasBounds; });

			std::array<float, 3> min{ -10.0f, -10.0f, -10.0f }, max{ 10.0f, 10.0f, 10.0f };
			bool                 have = false;
			for (const auto& m : a_meshes) {
				if (!m.hasBounds || (faceOnly && !m.faceGen))
					continue;
				for (int i = 0; i < 3; ++i) {
					min[i] = have ? std::min(min[i], m.min[i]) : m.min[i];
					max[i] = have ? std::max(max[i], m.max[i]) : m.max[i];
				}
				have = true;
			}

			using namespace DirectX;
			const XMFLOAT3 centre{ (min[0] + max[0]) * 0.5f, (min[1] + max[1]) * 0.5f, (min[2] + max[2]) * 0.5f };
			const float    radius = 0.5f * std::sqrt((max[0] - min[0]) * (max[0] - min[0]) + (max[1] - min[1]) * (max[1] - min[1]) + (max[2] - min[2]) * (max[2] - min[2]));

			constexpr float FOV   = XMConvertToRadians(30.0f);
			const float     dist  = std::max(radius, 1.0f) * a_request.margin / std::sin(FOV * 0.5f);
			const float     yaw   = XMConvertToRadians(a_request.yaw);
			const float     pitch = XMConvertToRadians(a_request.pitch);
			const XMVECTOR  dir   = XMVectorSet(std::sin(yaw) * std::cos(pitch), std::cos(yaw) * std::cos(pitch), std::sin(pitch), 0.0f);
			const XMVECTOR  at    = XMLoadFloat3(&centre);
			const XMVECTOR  eye   = XMVectorMultiplyAdd(dir, XMVectorReplicate(dist), at);

			// Right-handed, as the game's world is, so the picture isn't mirrored
			const XMMATRIX view = XMMatrixLookAtRH(eye, at, XMVectorSet(0.0f, 0.0f, 1.0f, 0.0f));
			const XMMATRIX proj = XMMatrixPerspectiveFovRH(FOV, 1.0f, std::max(dist - radius * 2.0f, 0.5f), dist + radius * 2.0f);
			XMStoreFloat4x4(&a_out.viewProj, XMMatrixTranspose(view * proj));
			XMStoreFloat3(&a_out.eyePos, eye);

			// The key light up and to one side of the camera
			XMStoreFloat3(&a_out.lightDir, XMVector3Normalize(XMVectorAdd(dir, XMVectorSet(-0.45f * std::cos(yaw), 0.45f * std::sin(yaw), 0.6f, 0.0f))));
		}

		// At most 4 a side, and never past 4096 pixels across
		std::uint32_t Supersample(std::uint32_t a_pixels, std::uint32_t a_asked)
		{
			std::uint32_t ss = std::clamp(a_asked, 1u, 4u);
			while (ss > 1 && a_pixels * ss > 4096)
				--ss;
			return ss;
		}

		// The target, a_ss times the picture a side, scaled down into a_rgba. Its colour is averaged as it's drawn, its alpha laid over
		// a clear background with what it covers multiplied in, then divided back out, so faint edges keep their colour rather than
		// fading to black as they would read as straight alpha
		void Resolve(const std::uint8_t* a_src, std::uint32_t a_pitch, std::uint32_t a_pixels, std::uint32_t a_ss, std::uint8_t* a_rgba)
		{
			const std::uint32_t n = a_ss * a_ss;
			for (std::uint32_t y = 0; y < a_pixels; ++y) {
				for (std::uint32_t x = 0; x < a_pixels; ++x) {
					std::uint32_t sum[4]{};
					for (std::uint32_t sy = 0; sy < a_ss; ++sy) {
						const auto* row = a_src + static_cast<std::size_t>(y * a_ss + sy) * a_pitch + static_cast<std::size_t>(x * a_ss) * 4;
						for (std::uint32_t sx = 0; sx < a_ss * 4; ++sx)
							sum[sx & 3] += row[sx];
					}
					auto* out = a_rgba + (static_cast<std::size_t>(y) * a_pixels + x) * 4;
					out[3]    = static_cast<std::uint8_t>((sum[3] + n / 2) / n);
					for (int c = 0; c < 3; ++c)
						out[c] = sum[3] ? static_cast<std::uint8_t>(std::min<std::uint32_t>(255, (sum[c] * 255 + sum[3] / 2) / sum[3])) : 0;
				}
			}
		}

		// The meshes from the camera in a_base, onto the backdrop unless a_transparent, read back into a_rgba
		bool Draw(ID3D11Device* a_device, ID3D11DeviceContext* a_ctx, const std::vector<Mesh>& a_meshes, const Params& a_base, std::uint32_t a_pixels,
			std::uint32_t a_supersample, bool a_transparent, std::uint8_t* a_rgba)
		{
			auto&               p      = g_pipe;
			const std::uint32_t ss     = Supersample(a_pixels, a_supersample);
			const std::uint32_t size   = a_pixels * ss;
			Targets*            target = EnsurePipeline(a_device) ? EnsureTargets(a_device, size) : nullptr;
			if (!target)
				return false;

			const Params& base   = a_base;
			const auto    upload = [&](const Params& a_params) {
				D3D11_MAPPED_SUBRESOURCE mapped{};
				if (FAILED(a_ctx->Map(p.params.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
					return false;
				std::memcpy(mapped.pData, &a_params, sizeof(a_params));
				a_ctx->Unmap(p.params.Get(), 0);
				return true;
			};

			StateGuard guard(a_ctx);

			const float clear[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
			a_ctx->ClearRenderTargetView(target->rtv.Get(), clear);
			a_ctx->ClearDepthStencilView(target->dsv.Get(), D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.0f, 0);
			ID3D11RenderTargetView* rtv = target->rtv.Get();
			a_ctx->OMSetRenderTargets(1, &rtv, target->dsv.Get());
			a_ctx->RSSetState(p.raster.Get());
			const D3D11_VIEWPORT viewport{ 0.0f, 0.0f, static_cast<float>(size), static_cast<float>(size), 0.0f, 1.0f };
			a_ctx->RSSetViewports(1, &viewport);
			a_ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
			a_ctx->GSSetShader(nullptr, nullptr, 0);
			a_ctx->HSSetShader(nullptr, nullptr, 0);
			a_ctx->DSSetShader(nullptr, nullptr, 0);

			ID3D11Buffer* cb = p.params.Get();
			a_ctx->VSSetConstantBuffers(0, 1, &cb);
			a_ctx->PSSetConstantBuffers(0, 1, &cb);
			if (!a_transparent && upload(base)) {
				a_ctx->OMSetBlendState(p.opaque.Get(), nullptr, 0xFFFFFFFF);
				a_ctx->OMSetDepthStencilState(p.depthOff.Get(), 0);
				a_ctx->IASetInputLayout(nullptr);
				a_ctx->VSSetShader(p.bgVs.Get(), nullptr, 0);
				a_ctx->PSSetShader(p.bgPs.Get(), nullptr, 0);
				a_ctx->Draw(3, 0);
			}
			a_ctx->PSSetShader(p.ps.Get(), nullptr, 0);
			ID3D11SamplerState* sampler = p.sampler.Get();
			a_ctx->PSSetSamplers(0, 1, &sampler);

			// A split shape's strong strands in the solid pass and its faint edges in the blended one, divided here
			constexpr float kSplit   = 0.5f;
			const auto      drawMesh = [&](const Mesh& a_mesh, bool a_blendPass) {
				Params params           = base;
				params.useTexture       = a_mesh.diffuse ? 1u : 0u;
				params.useAlpha         = a_mesh.useAlpha ? 1u : 0u;
				params.useTint          = a_mesh.hasTint ? 1u : 0u;
				params.useFaceTint      = a_mesh.faceTint ? 1u : 0u;
				params.useDetail        = a_mesh.faceTint && a_mesh.detail ? 1u : 0u;
				params.useNormalMap     = a_mesh.normalMap ? (a_mesh.tangentNormals ? 2u : 1u) : 0u;
				params.useGlow          = a_mesh.glow ? 1u : 0u;
				params.useEnv           = a_mesh.envMap && a_mesh.envScale > 0.0f ? (a_mesh.envUntinted ? 2u : 1u) : 0u;
				params.uvTransform      = { a_mesh.uvTransform[0], a_mesh.uvTransform[1], a_mesh.uvTransform[2], a_mesh.uvTransform[3] };
				params.useEnvMask       = a_mesh.envMask ? (a_mesh.envMaskInAlpha ? 2u : 1u) : 0u;
				params.envScale         = a_mesh.envScale;
				params.alpha            = a_mesh.alpha;
				params.cutoff           = a_mesh.split && !a_blendPass ? std::max(a_mesh.cutoff, kSplit) : a_mesh.cutoff;
				params.ceiling          = a_mesh.split && a_blendPass ? kSplit : 2.0f;
				params.tint             = { a_mesh.tint[0], a_mesh.tint[1], a_mesh.tint[2] };
				params.specularStrength = a_mesh.specularStrength;
				params.specularPower    = a_mesh.specularPower;
				params.emissive         = { a_mesh.emissive[0], a_mesh.emissive[1], a_mesh.emissive[2] };
				params.emissiveStrength = a_mesh.emissiveStrength;
				params.twoSided         = a_mesh.twoSided ? 1u : 0u;
				params.useVertexAlpha   = a_mesh.vertexAlpha ? 1u : 0u;
				params.blended          = a_blendPass ? 1u : 0u;
				params.useEffect        = a_mesh.effect ? 1u : 0u;
				params.usePalette       = a_mesh.effect && a_mesh.palette ? (a_mesh.paletteAlpha ? 2u : 1u) : 0u;
				params.useFalloff       = a_mesh.effect && a_mesh.falloff ? 1u : 0u;
				params.effectColour     = { a_mesh.effectColour[0], a_mesh.effectColour[1], a_mesh.effectColour[2], a_mesh.effectColour[3] };
				params.effectScale      = a_mesh.effectScale;
				params.falloffData      = { a_mesh.falloffData[0], a_mesh.falloffData[1], a_mesh.falloffData[2], a_mesh.falloffData[3] };
				params.useSkinTint      = a_mesh.skinTint && !a_mesh.effect ? 1u : 0u;
				params.skinTint         = { a_mesh.skinTintColour[0], a_mesh.skinTintColour[1], a_mesh.skinTintColour[2] };
				for (int r = 0; r < 3; ++r)
					params.turn[r] = { a_mesh.normalTurn[r * 3], a_mesh.normalTurn[r * 3 + 1], a_mesh.normalTurn[r * 3 + 2], 0.0f };
				if (!upload(params))
					return;
				a_ctx->RSSetState(!a_mesh.twoSided && a_mesh.windingFront ? p.rasterCullBack.Get() : p.raster.Get());

				// A caller's own vertices are the first 32 bytes of FUCK's, without the colour
				a_ctx->IASetInputLayout(a_mesh.plain ? p.plainLayout.Get() : p.layout.Get());
				a_ctx->VSSetShader(a_mesh.plain ? p.plainVs.Get() : p.vs.Get(), nullptr, 0);
				const UINT    stride = a_mesh.plain ? static_cast<UINT>(offsetof(Vertex, r)) : sizeof(Vertex), offset = 0;
				ID3D11Buffer* vb     = a_mesh.vertexBuffer.Get();
				a_ctx->IASetVertexBuffers(0, 1, &vb, &stride, &offset);
				a_ctx->IASetIndexBuffer(a_mesh.indexBuffer.Get(), DXGI_FORMAT_R32_UINT, 0);
				ID3D11ShaderResourceView* srvs[8] = { a_mesh.diffuse.Get(), a_mesh.faceTint.Get(), a_mesh.detail.Get(), a_mesh.normalMap.Get(), a_mesh.glow.Get(),
					a_mesh.envMap.Get(), a_mesh.envMask.Get(), a_mesh.palette.Get() };
				a_ctx->PSSetShaderResources(0, 8, srvs);
				a_ctx->DrawIndexed(a_mesh.indexCount, 0, 0);
			};

			// Solid first, then what blends, over them
			a_ctx->OMSetDepthStencilState(p.depthWrite.Get(), 0);
			a_ctx->OMSetBlendState(p.opaque.Get(), nullptr, 0xFFFFFFFF);
			for (const auto& mesh : a_meshes) {
				if (!mesh.blendAlpha || mesh.split)
					drawMesh(mesh, false);
			}
			// What blends laid on farthest first, as the game sorts it, by the middle of its bounds. One without bounds, a caller's own,
			// keeps its place in the order given
			std::vector<std::pair<float, const Mesh*>> blended;
			for (const auto& mesh : a_meshes) {
				if (!mesh.blendAlpha)
					continue;
				float away = 0.0f;
				if (mesh.hasBounds) {
					const float d[3] = { (mesh.min[0] + mesh.max[0]) * 0.5f - base.eyePos.x, (mesh.min[1] + mesh.max[1]) * 0.5f - base.eyePos.y,
						(mesh.min[2] + mesh.max[2]) * 0.5f - base.eyePos.z };
					away = d[0] * d[0] + d[1] * d[1] + d[2] * d[2];
				}
				blended.emplace_back(away, &mesh);
			}
			if (std::ranges::all_of(blended, [](const auto& a_b) { return a_b.second->hasBounds; }))
				std::ranges::stable_sort(blended, std::ranges::greater{}, &std::pair<float, const Mesh*>::first);

			a_ctx->OMSetDepthStencilState(p.depthTest.Get(), 0);
			for (const auto& [away, mesh] : blended) {
				// An additive shell, as many effect shaders and an eye's glossy outer layer are, adds its light to what's behind it
				a_ctx->OMSetBlendState(mesh->additive ? p.additive.Get() : p.blend.Get(), nullptr, 0xFFFFFFFF);
				drawMesh(*mesh, true);
			}

			ID3D11ShaderResourceView* none[8]{};
			a_ctx->PSSetShaderResources(0, 8, none);

			// Read back at once, which waits on the GPU. Fine for the odd picture
			a_ctx->CopyResource(target->staging.Get(), target->colour.Get());
			D3D11_MAPPED_SUBRESOURCE mapped{};
			if (FAILED(a_ctx->Map(target->staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
				return false;
			Resolve(static_cast<const std::uint8_t*>(mapped.pData), mapped.RowPitch, a_pixels, ss, a_rgba);
			a_ctx->Unmap(target->staging.Get(), 0);
			return true;
		}
