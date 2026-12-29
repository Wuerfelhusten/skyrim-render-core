#include "StudioCube.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace render::detail
{
	namespace
	{
		using Float3 = std::array<float, 3>;

		constexpr UINT SIDE = 64;
		constexpr UINT MIPS = 7;

		float  Dot(const Float3& a_l, const Float3& a_r) { return a_l[0] * a_r[0] + a_l[1] * a_r[1] + a_l[2] * a_r[2]; }
		Float3 Normalize(const Float3& a_v)
		{
			const float scale = 1.0f / std::sqrt(Dot(a_v, a_v));
			return { a_v[0] * scale, a_v[1] * scale, a_v[2] * scale };
		}

		// D3D's face order and directions: +X, -X, +Y, -Y, +Z, -Z.
		Float3 Direction(UINT a_face, float a_u, float a_v)
		{
			switch (a_face) {
			case 0:
				return Normalize({ 1.0f, -a_v, -a_u });
			case 1:
				return Normalize({ -1.0f, -a_v, a_u });
			case 2:
				return Normalize({ a_u, 1.0f, a_v });
			case 3:
				return Normalize({ a_u, -1.0f, -a_v });
			case 4:
				return Normalize({ a_u, -a_v, 1.0f });
			default:
				return Normalize({ -a_u, -a_v, -1.0f });
			}
		}

		struct Softbox
		{
			Float3 direction;
			float  reach;  // cosine of its half angle
			Float3 colour;
		};

		// A softbox spreads and dims as the surface gets rougher, which stands in for filtering the mips.
		Float3 Studio(const Float3& a_direction, float a_roughness)
		{
			static const std::array<Softbox, 4> LIGHTS{ {
				{ Normalize({ 0.15f, 1.0f, 0.25f }), 0.72f, { 1.00f, 0.98f, 0.95f } },
				{ Normalize({ -0.9f, 0.35f, 0.55f }), 0.86f, { 0.80f, 0.82f, 0.88f } },
				{ Normalize({ 0.95f, 0.25f, 0.40f }), 0.90f, { 0.62f, 0.60f, 0.56f } },
				{ Normalize({ 0.2f, 0.30f, -1.0f }), 0.88f, { 0.45f, 0.47f, 0.52f } },
			} };

			const float horizon = std::clamp(a_direction[1] * 0.5f + 0.5f, 0.0f, 1.0f);
			Float3      result{ 0.10f + 0.12f * horizon, 0.10f + 0.12f * horizon, 0.11f + 0.13f * horizon };
			const float spread = 0.04f + a_roughness * 0.9f;
			const float dim = 1.0f / (1.0f + a_roughness * 1.6f);
			for (const auto& light : LIGHTS) {
				const float t = std::clamp((Dot(a_direction, light.direction) - (light.reach - spread)) / (2.0f * spread), 0.0f, 1.0f);
				const float amount = t * t * (3.0f - 2.0f * t) * dim;
				for (std::size_t c = 0; c < 3; ++c) {
					result[c] += light.colour[c] * amount;
				}
			}
			return result;
		}

		std::uint8_t Byte(float a_value) { return static_cast<std::uint8_t>(std::lround(std::clamp(a_value, 0.0f, 1.0f) * 255.0f)); }
	}

	std::expected<ComPtr<ID3D11ShaderResourceView>, std::string> CreateStudioCube(ID3D11Device* a_device)
	{
		if (!a_device) {
			return std::unexpected("Studio cube map: no device");
		}
		std::vector<std::vector<std::uint8_t>> pixels;
		std::vector<D3D11_SUBRESOURCE_DATA>    data;
		pixels.reserve(std::size_t{ 6 } * MIPS);
		data.reserve(std::size_t{ 6 } * MIPS);
		for (UINT face = 0; face < 6; ++face) {
			for (UINT mip = 0; mip < MIPS; ++mip) {
				const UINT  side = SIDE >> mip;
				const float roughness = static_cast<float>(mip) / (MIPS - 1);
				auto&       image = pixels.emplace_back();
				image.reserve(std::size_t{ side } * side * 4);
				for (UINT y = 0; y < side; ++y) {
					for (UINT x = 0; x < side; ++x) {
						const float u = (static_cast<float>(x) + 0.5f) / static_cast<float>(side) * 2.0f - 1.0f;
						const float v = (static_cast<float>(y) + 0.5f) / static_cast<float>(side) * 2.0f - 1.0f;
						const auto  colour = Studio(Direction(face, u, v), roughness);
						image.insert(image.end(), { Byte(colour[0]), Byte(colour[1]), Byte(colour[2]), std::uint8_t{ 255 } });
					}
				}
				data.push_back({ image.data(), side * 4, 0 });
			}
		}

		D3D11_TEXTURE2D_DESC desc{};
		desc.Width = desc.Height = SIDE;
		desc.MipLevels = MIPS;
		desc.ArraySize = 6;
		desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
		desc.SampleDesc.Count = 1;
		desc.Usage = D3D11_USAGE_IMMUTABLE;
		desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
		desc.MiscFlags = D3D11_RESOURCE_MISC_TEXTURECUBE;

		Steps                            step;
		ComPtr<ID3D11Texture2D>          texture;
		ComPtr<ID3D11ShaderResourceView> view;
		step(a_device->CreateTexture2D(&desc, data.data(), &texture), "Studio cube map");
		if (!step.Failed()) {
			step(a_device->CreateShaderResourceView(texture.Get(), nullptr, &view), "Studio cube map view");
		}
		if (step.Failed()) {
			return std::unexpected(step.error);
		}
		return view;
	}
}
