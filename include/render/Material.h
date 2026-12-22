#pragma once
#include <array>
#include <cstdint>

struct ID3D11ShaderResourceView;

namespace render
{
	enum class Shading : std::uint8_t
	{
		kLit,
		kSkin,    // body, hands, feet: `tint` is the skin tone
		kFace,    // FaceGen: `faceTint` and `detail` on top of the diffuse
		kHair,    // `tint` is the hair colour, weighted by vertex green
		kEffect,  // BSEffectShaderProperty: unlit, `tint` * `tintScale`
	};

	enum class Blend : std::uint8_t
	{
		kOpaque,
		kAlpha,
		kAdditive,
	};

	// How a surface looks, independent of where it came from (NIF, engine shape, caller).
	// Null textures are allowed everywhere; each renderer has a neutral stand-in.
	// Shader resource views belong to the device the mesh is drawn on.
	struct Material
	{
		Shading shading = Shading::kLit;
		Blend   blend = Blend::kOpaque;
		float   alpha = 1.f;
		float   alphaCutoff = -1.f;  // pixels below are discarded; negative: no alpha test
		bool    twoSided = false;
		bool    vertexColour = false;
		bool    vertexAlpha = false;

		std::array<float, 3> tint{ 1.f, 1.f, 1.f };
		float                tintScale = 1.f;
		std::array<float, 2> uvOffset{};
		std::array<float, 2> uvScale{ 1.f, 1.f };

		ID3D11ShaderResourceView* diffuse = nullptr;
		ID3D11ShaderResourceView* normal = nullptr;  // alpha: specular mask
		bool                      normalModelSpace = false;
		ID3D11ShaderResourceView* faceTint = nullptr;
		ID3D11ShaderResourceView* detail = nullptr;

		float                     specularStrength = 0.f;
		float                     specularPower = 30.f;
		ID3D11ShaderResourceView* glow = nullptr;
		std::array<float, 3>      emissive{};
		float                     emissiveScale = 0.f;
		ID3D11ShaderResourceView* environment = nullptr;  // cube map
		ID3D11ShaderResourceView* environmentMask = nullptr;
		float                     environmentScale = 0.f;

		// kEffect only
		ID3D11ShaderResourceView* palette = nullptr;
		bool                      paletteColour = false;
		bool                      paletteAlpha = false;
	};
}
