#pragma once
#include "D3D.h"
#include "render/Camera.h"

#include <expected>
#include <optional>
#include <span>
#include <string>

namespace render::detail
{
	// What a shadow is drawn into. Of one picture at a time, so each surface has its own.
	struct ShadowMap
	{
		static constexpr UINT SIDE = 1024;

		void Create(ID3D11Device* a_device, Steps& a_step);

		// members
		ComPtr<ID3D11DepthStencilView>   depthDSV;
		ComPtr<ID3D11ShaderResourceView> depthSRV;
	};

	// The shadow the key light casts. Record it before the picture, then hand the map, Sampler(), and what
	// Record() returns to the model shader, which reads them through KEY_SHADOW_SHADER.
	class KeyShadow
	{
	public:
		struct Placed
		{
			DirectX::XMFLOAT4X4 viewProj{};  // for the shader, already transposed
			float               texelSize = 0.0f;  // in the model's units
		};

		[[nodiscard]] static std::expected<KeyShadow, std::string> Create(ID3D11Device* a_device);

		// Fits the light to every mesh with bounds, framed or not. Empty if there's nothing to cast, so
		// draw without a shadow. Leaves its own targets unbound.
		[[nodiscard]] std::optional<Placed> Record(ID3D11DeviceContext* a_context, std::span<const Mesh> a_meshes, const DirectX::XMFLOAT3& a_towardsLight, const ShadowMap& a_map) const;

		[[nodiscard]] ID3D11SamplerState* Sampler() const { return sampler.Get(); }

	private:
		// members
		ComPtr<ID3D11VertexShader>      vs;
		ComPtr<ID3D11PixelShader>       ps;
		ComPtr<ID3D11InputLayout>       layout;
		ComPtr<ID3D11Buffer>            constants;
		ComPtr<ID3D11DepthStencilState> depthWrite;
		ComPtr<ID3D11RasterizerState>   raster;
		ComPtr<ID3D11SamplerState>      sampler;
		ComPtr<ID3D11SamplerState>      colourSampler;
	};

	// Goes after MODEL_RESOURCES. Needs from Params: ShadowViewProj, ShadowTexel, ShadowStrength,
	// where a strength of 0 is no shadow.
	inline constexpr char KEY_SHADOW_SHADER[] = R"(
Texture2D<float>       ShadowMap  : register(t9);
SamplerComparisonState ShadowSamp : register(s1);

// How much of the key light gets here. n is the mesh's normal, not the normal map's, which would speckle
float KeyLit(float3 world, float3 n, float3 key)
{
    if (ShadowStrength <= 0.0) return 1.0;
    // Looked up a little off the surface, more so the more it turns from the light, so it doesn't shade itself
    float  away  = 1.0 - saturate(dot(n, key));
    float4 p     = mul(float4(world + n * ShadowTexel * (1.0 + 2.0 * away), 1.0), ShadowViewProj);
    float2 uv    = p.xy * float2(0.5, -0.5) + 0.5;
    float  lit   = 0.0;
    [unroll] for (int y = -1; y <= 1; ++y)
        [unroll] for (int x = -1; x <= 1; ++x)
            lit += ShadowMap.SampleCmpLevelZero(ShadowSamp, uv, p.z - 0.0005, int2(x, y));
    return lerp(1.0, lit / 9.0, ShadowStrength);
}
)";
}
