#pragma once
// Include after RE/Skyrim.h.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>

// Community Shaders' True PBR material, which it swaps in for the game's own. Layout from its source
// (GPL-3.0), as of August 2026. Finding it by class name follows Fitting Room by Mern (GPL-3.0).
namespace render::game::detail
{
	struct TruePbr
	{
		// Borrowed from the material, so take a reference before leaving the guarded read.
		RE::NiSourceTexture* rmaos = nullptr;
		float                roughnessScale = 1.0f;
		float                specularLevel = 0.04f;
	};

	// The class name MSVC keeps ahead of an object's virtual functions.
	[[nodiscard]] inline const char* ClassName(const void* a_object)
	{
		const auto* const table = *static_cast<const std::uintptr_t* const*>(a_object);
		const auto* const locator = table ? reinterpret_cast<const std::uint32_t*>(table[-1]) : nullptr;
		if (!locator || locator[0] != 1) {
			return nullptr;
		}
		const auto module = reinterpret_cast<std::uintptr_t>(locator) - locator[5];
		return reinterpret_cast<const char*>(module + locator[3] + 0x10);
	}

	// Call it inside Guarded(), as it reads another plugin's object. False leaves the material to be
	// read as an ordinary one.
	[[nodiscard]] inline bool ReadTruePbr(RE::BSLightingShaderMaterialBase* a_material, TruePbr& a_out)
	{
		constexpr auto           CLASS = ".?AVBSLightingShaderMaterialPBR@@";
		constexpr std::ptrdiff_t RMAOS = 0xD8;
		constexpr std::uint32_t  MAX_TEXTURES = 32;  // it has 9

		const char* const name = ClassName(a_material);
		if (!name || std::strcmp(name, CLASS) != 0) {
			return false;
		}
		// The offset is only right for the layout it was read from. The material lists its own textures,
		// so if this isn't one of them the layout has changed.
		auto* const          rmaos = *reinterpret_cast<RE::NiSourceTexture* const*>(reinterpret_cast<const std::byte*>(a_material) + RMAOS);
		RE::NiSourceTexture* textures[MAX_TEXTURES]{};
		const auto           count = (std::min)(a_material->GetTextures(textures), MAX_TEXTURES);
		if (!rmaos || std::find(textures, textures + count, rmaos) == textures + count) {
			return false;
		}
		a_out.rmaos = rmaos;
		a_out.roughnessScale = a_material->specularColorScale;
		a_out.specularLevel = a_material->specularPower;
		return true;
	}
}
