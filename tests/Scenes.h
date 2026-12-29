#pragma once
// Small procedural scenes that together use every branch of the model shader.
#include "Check.h"

#include "render/Mesh.h"

#include <DirectXMath.h>
#include <d3d11.h>

#include <cmath>
#include <functional>
#include <numbers>
#include <string>
#include <utility>
#include <vector>

namespace scenes
{
	using Texel = std::array<std::uint8_t, 4>;

	inline render::Ref<ID3D11ShaderResourceView> Texture(ID3D11Device* a_device, const std::function<Texel(int, int, int)>& a_texel, bool a_cube = false)
	{
		constexpr int                       SIZE = 64;
		const int                           faces = a_cube ? 6 : 1;
		std::vector<std::vector<Texel>>     pixels(faces, std::vector<Texel>(SIZE * SIZE));
		std::vector<D3D11_SUBRESOURCE_DATA> data;
		for (int f = 0; f < faces; ++f) {
			for (int y = 0; y < SIZE; ++y) {
				for (int x = 0; x < SIZE; ++x) {
					pixels[f][y * SIZE + x] = a_texel(x * 4, y * 4, f);
				}
			}
			data.push_back({ pixels[f].data(), SIZE * 4, 0 });
		}
		D3D11_TEXTURE2D_DESC                  desc{ SIZE, SIZE, 1, static_cast<UINT>(faces), DXGI_FORMAT_R8G8B8A8_UNORM, { 1, 0 }, D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, 0, a_cube ? D3D11_RESOURCE_MISC_TEXTURECUBE : 0u };
		render::Ref<ID3D11Texture2D>          texture;
		render::Ref<ID3D11ShaderResourceView> view;
		Require(SUCCEEDED(a_device->CreateTexture2D(&desc, data.data(), texture.Put())) && SUCCEEDED(a_device->CreateShaderResourceView(texture.Get(), nullptr, view.Put())), "test texture");
		return view;
	}

	inline Texel Byte(int a_r, int a_g, int a_b, int a_a = 255)
	{
		return { static_cast<std::uint8_t>(a_r), static_cast<std::uint8_t>(a_g), static_cast<std::uint8_t>(a_b), static_cast<std::uint8_t>(a_a) };
	}

	struct Shape
	{
		std::vector<render::Vertex> vertices;
		std::vector<std::uint32_t>  indices;
	};

	inline Shape Ball(float a_radius, DirectX::XMFLOAT3 a_centre = {}, bool a_normals = true)
	{
		constexpr int RINGS = 24, SEGMENTS = 32;
		Shape         out;
		for (int r = 0; r <= RINGS; ++r) {
			for (int s = 0; s <= SEGMENTS; ++s) {
				const float    t = std::numbers::pi_v<float> * r / RINGS, p = 2 * std::numbers::pi_v<float> * s / SEGMENTS;
				const float    x = std::sin(t) * std::cos(p), y = std::sin(t) * std::sin(p), z = std::cos(t);
				render::Vertex v{ a_centre.x + x * a_radius, a_centre.y + y * a_radius, a_centre.z + z * a_radius, 2.0f * s / SEGMENTS, 1.0f * r / RINGS, x, y, z };
				if (!a_normals) {
					v.nx = v.ny = v.nz = 0.0f;
				}
				v.r = 0.6f + 0.4f * x, v.g = 0.5f + 0.5f * z, v.b = 0.8f, v.a = 0.5f + 0.5f * y;
				out.vertices.push_back(v);
			}
		}
		for (int r = 0; r < RINGS; ++r) {
			for (int s = 0; s < SEGMENTS; ++s) {
				const auto a = static_cast<std::uint32_t>(r * (SEGMENTS + 1) + s), b = a + SEGMENTS + 1;
				out.indices.insert(out.indices.end(), { a, b, a + 1, a + 1, b, b + 1 });
			}
		}
		return out;
	}

	// For exact colours: Ball() gives every vertex a colour of its own.
	inline Shape White(Shape a_shape)
	{
		for (auto& v : a_shape.vertices) {
			v.r = v.g = v.b = v.a = 1.0f;
		}
		return a_shape;
	}

	struct Scene
	{
		std::string               name;
		std::vector<render::Mesh> meshes;
	};

	inline render::Mesh Upload(ID3D11Device* a_device, Shape a_shape, const render::Material& a_look = {})
	{
		render::Mesh mesh;
		static_cast<render::Material&>(mesh) = a_look;
		const auto geometry = render::Geometry::Build(std::move(a_shape.vertices), std::move(a_shape.indices));
		Require(geometry && render::Upload(a_device, *geometry, mesh), "test mesh");
		return mesh;
	}

	// As a caller's own vertices come: 32 bytes each, without the colour.
	inline render::Mesh UploadPlain(ID3D11Device* a_device, const Shape& a_shape, const render::Material& a_look = {}, bool a_bounds = true)
	{
		constexpr std::size_t  SIZE = offsetof(render::Vertex, r);
		auto                   mesh = Upload(a_device, a_shape, a_look);
		std::vector<std::byte> bytes;
		for (const auto& v : a_shape.vertices) {
			const auto* first = reinterpret_cast<const std::byte*>(&v);
			bytes.insert(bytes.end(), first, first + SIZE);
		}
		const D3D11_BUFFER_DESC      desc{ static_cast<UINT>(bytes.size()), D3D11_USAGE_IMMUTABLE, D3D11_BIND_VERTEX_BUFFER };
		const D3D11_SUBRESOURCE_DATA data{ bytes.data() };
		Require(SUCCEEDED(a_device->CreateBuffer(&desc, &data, mesh.vertexBuffer.Put())), "plain vertices");
		mesh.plain = true;
		mesh.hasBounds = a_bounds;
		return mesh;
	}

	inline std::vector<Scene> All(ID3D11Device* a_device)
	{
		const auto diffuse = Texture(a_device, [](int x, int y, int) { return Byte(80 + x / 2, 220 - y / 2, (x ^ y) & 0xC0, x); });
		const auto bumps = Texture(a_device, [](int x, int y, int) { return Byte(128 + static_cast<int>(60 * std::sin(x * 0.2)), 128 + static_cast<int>(60 * std::cos(y * 0.2)), 230, 255 - y); });
		const auto mask = Texture(a_device, [](int x, int y, int) { return Byte(x, y, 128, 255 - x); });
		// Opaque, as one with colours and an alpha is a complex material's, which FUCK never drew
		const auto redMask = Texture(a_device, [](int x, int y, int) { return Byte(x, y, 128); });
		const auto cube = Texture(a_device, [](int x, int y, int f) { return Byte(40 * f, x, y); }, true);

		std::vector<Scene> out;
		const auto         add = [&](std::string a_name, const std::function<void(render::Material&)>& a_look, bool a_normals = true) {
            render::Material look;
            look.diffuse = diffuse;
            a_look(look);
            out.push_back({ std::move(a_name), { Upload(a_device, Ball(20.0f, {}, a_normals), look) } });
		};
		add("untextured", [](auto& m) { m.diffuse = nullptr; });
		add("textured", [](auto&) {});
		add("no stored normals", [](auto&) {}, false);
		add("one-sided", [](auto& m) { m.twoSided = false; });
		add("uv transform", [](auto& m) { m.uvTransform = { 0.25f, 0.1f, 3.0f, 2.0f }; });
		add("tangent normals", [&](auto& m) { m.normalMap = bumps, m.tangentNormals = true, m.specularStrength = 0.8f; });
		add("model space normals", [&](auto& m) { m.normalMap = bumps, m.normalTurn = { 0, 1, 0, -1, 0, 0, 0, 0, 1 }; });
		add("hair", [](auto& m) { m.hasTint = true, m.tint = { 0.5f, 0.3f, 0.1f }; });
		add("skin", [](auto& m) { m.skinTint = true, m.skinTintColour = { 0.7f, 0.5f, 0.4f }; });
		add("face", [&](auto& m) { m.faceGen = true, m.faceTint = mask, m.detail = Texture(a_device, [](int x, int, int) { return Byte(64, 60 + x / 32, 64); }); });
		add("glow", [&](auto& m) { m.glow = mask, m.emissive = { 1.0f, 0.4f, 0.1f }, m.emissiveStrength = 1.5f; });
		add("environment", [&](auto& m) { m.envMap = cube, m.envScale = 0.8f; });
		add("environment, red mask", [&](auto& m) { m.envMap = cube, m.envMask = redMask, m.envScale = 1.0f; });
		add("eye", [&](auto& m) { m.envMap = cube, m.envMask = mask, m.envMaskInAlpha = m.envUntinted = true, m.envScale = 1.0f; });
		add("alpha test", [](auto& m) { m.useAlpha = true, m.cutoff = 0.5f; });
		add("alpha blend", [](auto& m) { m.useAlpha = m.blendAlpha = true, m.alpha = 0.8f; });
		add("alpha test and blend", [](auto& m) { m.useAlpha = m.blendAlpha = m.split = true, m.cutoff = 0.1f; });
		add("vertex alpha", [](auto& m) { m.vertexAlpha = m.blendAlpha = true, m.twoSided = false; });
		add("effect", [](auto& m) { m.effect = m.blendAlpha = m.additive = true, m.effectColour = { 0.4f, 0.8f, 1.0f, 0.7f }, m.effectScale = 1.6f; });
		add("effect palette and falloff", [&](auto& m) { m.effect = m.blendAlpha = m.paletteAlpha = m.falloff = true, m.palette = mask, m.falloffData = { 0.9f, 0.2f, 0.1f, 1.0f }; });

		render::Material solid;
		solid.diffuse = diffuse;
		render::Material glass;
		glass.blendAlpha = true;
		glass.alpha = 0.4f;
		render::Material shine = glass;
		shine.additive = true;
		out.push_back({ "several, sorted", { Upload(a_device, Ball(8, { 0, 12, 0 }), glass), Upload(a_device, Ball(10), solid), Upload(a_device, Ball(8, { 6, -14, 4 }), glass), Upload(a_device, Ball(9, { -8, 4, 6 }), shine) } });

		render::Material hair = solid;
		hair.hasTint = hair.vertexAlpha = true;
		hair.tint = { 0.5f, 0.3f, 0.1f };
		out.push_back({ "plain", { UploadPlain(a_device, Ball(20), solid) } });
		out.push_back({ "plain hair", { UploadPlain(a_device, Ball(20), hair) } });
		out.push_back({ "plain, blended without bounds", { Upload(a_device, Ball(10), solid), UploadPlain(a_device, Ball(8, { 0, 12, 0 }), glass, false), UploadPlain(a_device, Ball(8, { 6, -14, 4 }), shine, false), UploadPlain(a_device, Ball(9, { 0, 16, 2 }), glass, false) } });
		// Below a radius of 1 the camera stops coming closer.
		out.push_back({ "tiny", { Upload(a_device, Ball(0.4f), solid) } });
		out.push_back({ "small, blended", { Upload(a_device, Ball(0.8f), glass), Upload(a_device, Ball(0.4f), solid) } });
		out.push_back({ "huge", { Upload(a_device, Ball(900), glass), Upload(a_device, Ball(880), solid) } });
		return out;
	}
}
