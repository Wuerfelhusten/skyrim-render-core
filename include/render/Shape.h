#pragma once
#include "render/Ref.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

struct ID3D11ShaderResourceView;

// A game shape as it lies in memory: plain bytes and numbers, nothing interpreted. The game layer
// fills it on the game thread; render::Decode() turns it into geometry and a material anywhere.
namespace render
{
	// As the game composes them: point * scale, turned by rotate, plus translate.
	struct Transform
	{
		std::array<float, 9> rotate{ 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f };  // rows, for column vectors
		std::array<float, 3> translate{};
		float                scale = 1.0f;
	};

	struct RawTexture
	{
		Ref<ID3D11ShaderResourceView> view;  // on the game's device; load path instead to draw on another
		std::string                   path;  // set without a view: the game hasn't loaded it yet
	};

	struct RawMaterial
	{
		enum class Kind : std::uint8_t
		{
			kNone,
			kLighting,
			kEffect,
		};
		// Of BSShaderMaterial; the ones that are drawn in a way of their own.
		enum Feature : std::int32_t
		{
			kEnvironmentMap = 1,
			kGlowMap = 2,
			kFaceGen = 4,
			kFaceGenRGBTint = 5,
			kHairTint = 6,
			kEye = 16,
		};
		// Of BSShaderProperty; the ones that are read.
		enum Flag : std::uint64_t
		{
			kSpecular = 1ull << 0,
			kVertexAlpha = 1ull << 3,
			kPaletteColour = 1ull << 4,
			kPaletteAlpha = 1ull << 5,
			kFalloff = 1ull << 6,
			kModelSpaceNormals = 1ull << 12,
			kScreendoorAlphaFade = 1ull << 19,
			kOwnEmit = 1ull << 22,
			kTwoSided = 1ull << 36,
			kVertexColours = 1ull << 37,
			kHasGlowMap = 1ull << 38,
			kPremultAlpha = 1ull << 51,
		};

		// Whether the game lights it by its own colour, which a glow texture needs too.
		[[nodiscard]] bool Emits() const { return emissive && ((flags & (kOwnEmit | kHasGlowMap)) || emissiveScale > 0.01f); }

		// members
		Kind          kind = Kind::kNone;
		std::int32_t  feature = 0;
		std::uint64_t flags = 0;
		float         propertyAlpha = 1.0f;

		bool          hasAlphaProperty = false;
		std::uint16_t alphaFlags = 0;
		std::uint8_t  alphaThreshold = 0;

		std::array<float, 2> uvOffset{};
		std::array<float, 2> uvScale{ 1.0f, 1.0f };

		// Lighting shader
		float                               materialAlpha = 1.0f;
		float                               specularPower = 1.0f;
		float                               specularScale = 1.0f;
		std::optional<std::array<float, 3>> emissive;
		float                               emissiveScale = 0.0f;
		std::array<float, 3>                tint{ 1.0f, 1.0f, 1.0f };  // hair or skin, by feature
		float                               envScale = 0.0f;
		RawTexture                          normal;
		RawTexture                          faceTint;
		RawTexture                          detail;
		RawTexture                          envMap;
		RawTexture                          envMask;
		RawTexture                          glow;
		RawTexture                          surface;  // True PBR's, or where skin shines
		bool                                truePbr = false;
		float                               roughnessScale = 1.0f;
		float                               specularLevel = 0.04f;

		// Effect shader
		std::array<float, 4> effectColour{ 1.0f, 1.0f, 1.0f, 1.0f };
		float                effectScale = 1.0f;
		std::array<float, 4> falloff{ 1.0f, 0.0f, 1.0f, 1.0f };  // start and stop angle, start and stop opacity
		RawTexture           palette;

		RawTexture diffuse;  // both
	};

	struct RawVertices
	{
		std::uint64_t             descriptor = 0;  // BSGraphics::VertexDesc
		std::vector<std::uint8_t> bytes;
	};

	// A skin partition, or all of an unskinned shape.
	struct RawPartition
	{
		static constexpr std::uint32_t NO_BUFFER = ~0u;

		// members
		std::uint32_t              buffer = NO_BUFFER;  // in RawShape::buffers
		std::uint32_t              triangles = 0;       // as the game counts them; indices is empty if its list is missing
		std::vector<std::uint16_t> indices;
		std::vector<std::uint16_t> vertexMap;       // only where nothing but it can tell what the indices count
		bool                       visible = true;  // false for a body part the game hides, e.g. under armour
	};

	struct RawBone
	{
		std::optional<Transform> world;  // none: the skeleton lacks it
		Transform                skinToBone;
	};

	struct RawShape
	{
		std::string name;
		bool        faceBranch = false;  // below a BSFaceGenNiNode
		bool        skinned = false;
		bool        dynamic = false;  // a BSDynamicTriShape

		Transform toModel;  // world to the space of the model's root
		Transform world;
		Transform local;

		std::uint32_t                     vertexCount = 0;          // of every buffer
		std::uint32_t                     trishapeVertexCount = 0;  // what the shape itself says
		std::vector<std::array<float, 4>> dynamicPositions;         // morphed; they replace the buffer's
		std::vector<RawVertices>          buffers;                  // normally one that all partitions share
		std::vector<RawPartition>         partitions;
		std::vector<RawBone>              bones;  // NiSkinData's, which the vertices count directly
		Transform                         rootParentToSkin;
		std::optional<std::uint32_t>      referenceBone;  // the bone to compare with source by

		RawMaterial material;

		// The shape of the same name in a geometry source, whose positions replace this one's
		// where both have the same triangles.
		std::shared_ptr<const RawShape> source;
	};
}
