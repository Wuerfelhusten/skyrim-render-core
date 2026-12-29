#include "render/Decode.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <string_view>

// The two looks are FUCK's ReadMaterial (portraits) and ReadMeshMaterial (items). The numbers are theirs.
namespace render
{
	namespace
	{
		float Finite(float a_value, float a_min, float a_max, float a_fallback)
		{
			return std::isfinite(a_value) ? std::clamp(a_value, a_min, a_max) : a_fallback;
		}

		template <std::size_t N>
		std::array<float, N> Colour(const std::array<float, N>& a_colour, float a_fallback, float a_max = 1.0f)
		{
			auto result = a_colour;
			for (auto& channel : result) {
				channel = Finite(channel, 0.0f, a_max, a_fallback);
			}
			return result;
		}

		bool NamesEye(std::string_view a_path)
		{
			constexpr std::string_view EYE = "eye";
			return !std::ranges::search(a_path, EYE, {}, [](unsigned char a_c) { return static_cast<char>(std::tolower(a_c)); }).empty();
		}

		struct AlphaMode
		{
			explicit AlphaMode(const RawMaterial& a_material) :
				present(a_material.hasAlphaProperty),
				blending(present && (a_material.alphaFlags & 1)),
				testing(present && (a_material.alphaFlags >> 9 & 1)),
				source(a_material.alphaFlags >> 1 & 15),
				destination(a_material.alphaFlags >> 5 & 15) {}

			// members
			bool present;
			bool blending;
			bool testing;
			int  source;
			int  destination;
		};
		// NiAlphaProperty::AlphaFunction
		constexpr int kOne = 0;
		constexpr int kSrcAlpha = 6;
		constexpr int kInvSrcAlpha = 7;

		void ReadUVs(const RawMaterial& a_in, Material& a_out)
		{
			// A scale of nothing would spread one texel over the whole shape. Materials built at
			// run time can leave it unset, so it counts as no transform.
			constexpr float LIMIT = 1024.0f;
			const float     u = Finite(a_in.uvScale[0], -LIMIT, LIMIT, 1.0f);
			const float     v = Finite(a_in.uvScale[1], -LIMIT, LIMIT, 1.0f);
			if (std::abs(u) >= 1e-4f && std::abs(v) >= 1e-4f) {
				a_out.uvTransform = { Finite(a_in.uvOffset[0], -LIMIT, LIMIT, 0.0f), Finite(a_in.uvOffset[1], -LIMIT, LIMIT, 0.0f), u, v };
			}
		}

		Material DecodeEffect(const RawMaterial& a_in)
		{
			Material   out;
			const auto has = [&](RawMaterial::Flag a_flag) { return (a_in.flags & a_flag) != 0; };
			ReadUVs(a_in, out);
			out.effect = true;
			out.diffuse = a_in.diffuse.view;
			out.effectColour = Colour(a_in.effectColour, 1.0f);
			out.effectScale = Finite(a_in.effectScale, 0.0f, 8.0f, 1.0f);
			if (has(RawMaterial::kPaletteColour)) {
				out.palette = a_in.palette.view;
				out.paletteAlpha = out.palette && has(RawMaterial::kPaletteAlpha);
			}
			if (has(RawMaterial::kFalloff)) {
				out.falloff = true;
				out.falloffData = { Finite(a_in.falloff[0], -1.0f, 1.0f, 1.0f), Finite(a_in.falloff[1], -1.0f, 1.0f, 0.0f),
					                Finite(a_in.falloff[2], 0.0f, 1.0f, 1.0f), Finite(a_in.falloff[3], 0.0f, 1.0f, 1.0f) };
			}
			out.alpha = Finite(a_in.propertyAlpha, 0.0f, 1.0f, 1.0f);
			out.twoSided = has(RawMaterial::kTwoSided);
			out.vertexAlpha = out.useAlpha = out.blendAlpha = true;
			out.cutoff = 0.003f;
			const AlphaMode mode(a_in);
			out.additive = mode.blending && mode.destination == kOne;
			return out;
		}

		void ReadFeature(const RawMaterial& a_in, bool a_emits, Material& a_out)
		{
			// The game's own go up to 2, and a highlight over a dark texture goes far higher.
			constexpr float HAIR_TINT_LIMIT = 128.0f;
			switch (a_in.feature) {
			case RawMaterial::kHairTint:
				a_out.hasTint = true;
				a_out.tint = Colour(a_in.tint, 1.0f, HAIR_TINT_LIMIT);
				break;
			case RawMaterial::kFaceGenRGBTint:
				a_out.skinTint = true;
				a_out.skinTintColour = Colour(a_in.tint, 1.0f);
				break;
			case RawMaterial::kEnvironmentMap:
			case RawMaterial::kEye:
				a_out.envMap = a_in.envMap.view;
				a_out.envMask = a_in.envMask.view;
				a_out.envScale = Finite(a_in.envScale, 0.0f, 4.0f, 0.0f);
				// Some eyes use the environment shader: their cornea must not be tinted like metal.
				a_out.envUntinted = a_in.feature == RawMaterial::kEye || NamesEye(a_in.envMap.path) || NamesEye(a_in.envMask.path);
				if (a_in.feature == RawMaterial::kEnvironmentMap && !a_out.envMask) {
					a_out.envMask = a_in.normal.view;
					a_out.envMaskInAlpha = static_cast<bool>(a_out.envMask);
				}
				break;
			case RawMaterial::kGlowMap:
				if (a_emits && a_in.glow.view) {
					a_out.glow = a_in.glow.view;
					a_out.emissiveStrength = Finite(a_in.emissiveScale, 0.0f, 2.0f, 0.0f);
				}
				break;
			default:
				break;
			}
		}

		// What a portrait does differently: its light is tuned to one fixed shine, and a shape that is
		// both blended and cut is split, so that a beard's strong strands hide what is behind them.
		void MakePortrait(const RawMaterial& a_in, const AlphaMode& a_mode, Material& a_out)
		{
			const Material defaults;
			a_out.specularStrength = defaults.specularStrength;
			a_out.specularPower = defaults.specularPower;
			if (!a_out.glow) {
				a_out.emissive = defaults.emissive;
				a_out.emissiveStrength = defaults.emissiveStrength;
			}
			if (a_in.feature == RawMaterial::kFaceGen) {
				a_out.faceTint = a_in.faceTint.view;
				a_out.detail = a_in.detail.view;
				a_out.faceGen = true;
			}
			const bool faded = a_out.alpha < 0.995f;
			a_out.useAlpha = faded || a_mode.testing || a_mode.blending;
			a_out.blendAlpha = faded || a_mode.blending;
			a_out.split = a_mode.blending && a_mode.testing;
			a_out.cutoff = !a_mode.present ? 0.0f : a_mode.testing ? std::clamp(a_in.alphaThreshold / 255.0f, 0.005f, 0.95f)
			                                                       : 0.005f;
		}
	}

	std::optional<Material> DecodeMaterial(const RawMaterial& a_in, Look a_look)
	{
		if (a_in.kind == RawMaterial::Kind::kEffect) {
			return DecodeEffect(a_in);
		}
		if (a_in.kind != RawMaterial::Kind::kLighting) {
			return std::nullopt;
		}
		const auto      has = [&](std::uint64_t a_flags) { return (a_in.flags & a_flags) != 0; };
		const AlphaMode mode(a_in);
		Material        out;
		ReadUVs(a_in, out);
		out.diffuse = a_in.diffuse.view;
		out.normalMap = a_in.normal.view;
		out.tangentNormals = out.normalMap && !has(RawMaterial::kModelSpaceNormals);
		out.alpha = Finite(a_in.propertyAlpha, 0.0f, 1.0f, 1.0f) * Finite(a_in.materialAlpha, 0.0f, 1.0f, 1.0f);
		out.vertexAlpha = has(RawMaterial::kVertexAlpha);
		out.twoSided = has(RawMaterial::kTwoSided);

		out.surface = a_in.surface.view;
		out.truePbr = a_in.truePbr && out.surface;
		if (out.truePbr) {
			out.roughnessScale = Finite(a_in.roughnessScale, 0.0f, 4.0f, 1.0f);
			out.specularLevel = Finite(a_in.specularLevel, 0.0f, 1.0f, 0.04f);
		}

		out.specularStrength = has(RawMaterial::kSpecular) ? std::clamp(0.04f + Finite(a_in.specularScale, 0.0f, 2.5f, 1.0f) * 0.055f, 0.02f, 0.18f) : 0.045f;
		out.specularPower = Finite(a_in.specularPower, 10.0f, 96.0f, 42.0f);

		const bool emits = a_in.Emits();
		if (emits) {
			out.emissive = Colour(*a_in.emissive, 0.0f);
			out.emissiveStrength = Finite(a_in.emissiveScale * 0.12f, 0.0f, 0.32f, 0.0f);
		}
		ReadFeature(a_in, emits, out);

		const bool fades = out.alpha < 0.995f || out.vertexAlpha || has(RawMaterial::kScreendoorAlphaFade | RawMaterial::kPremultAlpha);
		// One that is cut too and blends in an unusual way is drawn solid: its cut shapes it.
		const bool plainBlend = mode.source == kSrcAlpha && mode.destination == kInvSrcAlpha;
		out.useAlpha = fades || mode.testing || mode.blending;
		out.blendAlpha = fades || (mode.blending && (plainBlend || !mode.testing));
		out.additive = out.blendAlpha && mode.blending && mode.destination == kOne;
		if (mode.testing) {
			out.cutoff = std::clamp(a_in.alphaThreshold > 0 ? a_in.alphaThreshold / 255.0f : 0.04f, 0.005f, 0.95f);
		} else if (mode.blending) {
			out.cutoff = 0.005f;
		}
		if (a_look == Look::kPortrait) {
			MakePortrait(a_in, mode, out);
		}
		return out;
	}
}
