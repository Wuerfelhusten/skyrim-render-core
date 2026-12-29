#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string_view>

// Slot meanings and the complex material test follow PGPatcher by hakasapl (GPL-3.0).
namespace render
{
	// Of BSTextureSet. What a slot holds depends on the shader.
	enum class TextureSlot : std::uint8_t
	{
		kDiffuse = 0,
		kNormal = 1,         // model space on skin
		kGlow = 2,           // or skin's _sk, or soft light
		kHeight = 3,         // parallax
		kEnvironment = 4,    // cube map
		kEnvironmentMask = 5,  // or complex material, or True PBR's RMAOS
		kInner = 6,          // multilayer, or True PBR's coat normal or fuzz
		kBacklight = 7,      // or skin's specular, or True PBR's subsurface or coat colour
	};

	enum class SurfaceKind : std::uint32_t
	{
		kPlain = 0,
		kTruePbr = 1,  // surface texture: roughness, metal, occlusion, reflectance
		kComplex = 2,  // environment mask: reflection, gloss, metal, height
		kSkin = 3,     // surface texture: where it shines
	};

	enum class MaskKind : std::uint8_t
	{
		kPlain,
		kComplex,
	};

	using Texel = std::array<std::uint8_t, 4>;  // RGBA

	// a_texels are samples from all over an environment mask. Its format has to have an alpha channel.
	[[nodiscard]] MaskKind ClassifyMask(std::span<const Texel> a_texels);

	// The black cube map complex material ships with, for the game to replace with a live one.
	[[nodiscard]] bool IsPlaceholderCube(std::string_view a_path);
}
