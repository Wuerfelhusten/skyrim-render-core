#include "render/game/Capture.h"

#include <RE/Skyrim.h>

#include "Compat.h"
#include "Guard.h"
#include "TruePbr.h"

#include <d3d11.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <format>
#include <optional>
#include <ranges>
#include <tuple>
#include <unordered_set>
#include <utility>

namespace render::game
{
	namespace
	{
		using detail::Access;
		using detail::Guarded;
		using detail::GuardedLocked;
		using Clock = std::chrono::steady_clock;

		// Far beyond any real model: they end a broken one.
		constexpr unsigned      MAX_DEPTH = 128;
		constexpr std::size_t   MAX_NODES = 20000;
		constexpr std::size_t   MAX_SHAPES = 512;
		constexpr std::uint32_t MAX_PARTITIONS = 512;
		constexpr std::uint32_t MAX_BONES = 4096;
		constexpr std::uint32_t MAX_VERTICES = 65536;
		constexpr std::size_t   MAX_INDICES = 6'000'000;
		constexpr std::size_t   MAX_TOTAL_VERTICES = 4'000'000;
		constexpr std::size_t   MAX_TOTAL_INDICES = 12'000'000;
		// Of one step, besides its time.
		constexpr unsigned NODES_PER_STEP = 256;
		constexpr unsigned SHAPES_PER_STEP = 8;

		using Feature = RE::BSShaderMaterial::Feature;
		using ShaderFlag = RE::BSShaderProperty::EShaderPropertyFlag;
		constexpr bool Same(RawMaterial::Feature a_ours, Feature a_game) { return static_cast<std::int32_t>(a_ours) == static_cast<std::int32_t>(a_game); }
		constexpr bool Same(RawMaterial::Flag a_ours, ShaderFlag a_game) { return static_cast<std::uint64_t>(a_ours) == static_cast<std::uint64_t>(a_game); }
		static_assert(Same(RawMaterial::kEnvironmentMap, Feature::kEnvironmentMap) && Same(RawMaterial::kGlowMap, Feature::kGlowMap) &&
		              Same(RawMaterial::kFaceGen, Feature::kFaceGen) && Same(RawMaterial::kFaceGenRGBTint, Feature::kFaceGenRGBTint) &&
		              Same(RawMaterial::kHairTint, Feature::kHairTint) && Same(RawMaterial::kEye, Feature::kEye));
		static_assert(Same(RawMaterial::kSpecular, ShaderFlag::kSpecular) && Same(RawMaterial::kVertexAlpha, ShaderFlag::kVertexAlpha) &&
		              Same(RawMaterial::kPaletteColour, ShaderFlag::kGrayscaleToPaletteColor) && Same(RawMaterial::kPaletteAlpha, ShaderFlag::kGrayscaleToPaletteAlpha) &&
		              Same(RawMaterial::kFalloff, ShaderFlag::kFalloff) && Same(RawMaterial::kModelSpaceNormals, ShaderFlag::kModelSpaceNormals) &&
		              Same(RawMaterial::kScreendoorAlphaFade, ShaderFlag::kScreendoorAlphaFade) && Same(RawMaterial::kOwnEmit, ShaderFlag::kOwnEmit) &&
		              Same(RawMaterial::kTwoSided, ShaderFlag::kTwoSided) && Same(RawMaterial::kVertexColours, ShaderFlag::kVertexColors) &&
		              Same(RawMaterial::kHasGlowMap, ShaderFlag::kGlowMap) && Same(RawMaterial::kPremultAlpha, ShaderFlag::kPremultAlpha));
		static_assert(sizeof(RE::BSGraphics::VertexDesc) == sizeof(RawVertices::descriptor));

		Transform Convert(const RE::NiTransform& a_transform)
		{
			const auto& r = a_transform.rotate.entry;
			const auto& t = a_transform.translate;
			return { { r[0][0], r[0][1], r[0][2], r[1][0], r[1][1], r[1][2], r[2][0], r[2][1], r[2][2] }, { t.x, t.y, t.z }, a_transform.scale };
		}

		std::array<float, 3> Convert(const RE::NiColor& a_colour) { return { a_colour.red, a_colour.green, a_colour.blue }; }

		// Fixed, so that a guarded read can fill it. Cut off where longer than any path of the game.
		struct Text
		{
			void Read(const char* a_text)
			{
				if (a_text) {
					strncpy_s(text, a_text, _TRUNCATE);
				}
			}

			// members
			char text[512]{};
		};

		[[nodiscard]] bool Copy(void* a_to, const void* a_from, std::size_t a_size)
		{
			return Guarded([&] { std::memcpy(a_to, a_from, a_size); });
		}

		// ---- what a shape says about itself ----

		struct Head
		{
			Text                            name;
			RE::NiTransform                 local;
			RE::NiTransform                 world;
			std::uint32_t                   vertices = 0;
			RE::BSDynamicTriShape*          dynamic = nullptr;
			RE::NiSkinInstance*             skin = nullptr;  // set only with partitions, which the game then draws from
			RE::NiSkinData*                 skinData = nullptr;
			std::uint32_t                   bones = 0;
			RE::NiTransform                 rootParentToSkin;
			RE::NiSkinPartition::Partition* partitions = nullptr;
			std::uint32_t                   partitionCount = 0;
			std::uint32_t                   partitionVertices = 0;
			bool                            shader = false;
			RawMaterial::Kind               kind = RawMaterial::Kind::kNone;
			float                           materialAlpha = 1.0f;
		};

		RawMaterial::Kind KindOf(RE::BSShaderProperty* a_property)
		{
			if (!a_property || !a_property->material) {
				return RawMaterial::Kind::kNone;
			}
			if (netimmerse_cast<RE::BSEffectShaderProperty*>(a_property)) {
				return RawMaterial::Kind::kEffect;
			}
			return netimmerse_cast<RE::BSLightingShaderProperty*>(a_property) ? RawMaterial::Kind::kLighting : RawMaterial::Kind::kNone;
		}

		[[nodiscard]] bool ReadHead(RE::BSTriShape* a_shape, Head& a_out)
		{
			return Guarded([&] {
				a_out.name.Read(a_shape->name.c_str());
				a_out.local = a_shape->local;
				a_out.world = a_shape->world;
				a_out.vertices = compat::ShapeData(a_shape).vertexCount;
				a_out.dynamic = a_shape->AsDynamicTriShape();

				const auto& geometry = compat::GeometryData(a_shape);
				auto* const skin = geometry.skinInstance.get();
				auto* const partition = skin ? skin->skinPartition.get() : nullptr;
				if (partition && partition->numPartitions) {
					a_out.skin = skin;
					a_out.partitions = partition->partitions.data();
					a_out.partitionCount = partition->numPartitions;
					a_out.partitionVertices = partition->vertexCount;
					a_out.skinData = skin->skinData.get();
					if (a_out.skinData) {
						a_out.bones = compat::BoneCount(a_out.skinData);
						a_out.rootParentToSkin = a_out.skinData->rootParentToSkin;
					}
				}

				auto* const property = geometry.shaderProperty.get();
				a_out.shader = property != nullptr;
				a_out.kind = KindOf(property);
				if (a_out.kind == RawMaterial::Kind::kLighting) {
					a_out.materialAlpha = static_cast<RE::BSLightingShaderMaterialBase*>(property->material)->materialAlpha;
				}
			});
		}

		bool BrokenSkin(const Head& a_head)
		{
			return a_head.skin && (!a_head.partitions || a_head.partitionCount > MAX_PARTITIONS || a_head.bones > MAX_BONES || a_head.partitionVertices > MAX_VERTICES);
		}

		// Why a shape is left out before anything is copied; null if it isn't.
		const char* ReasonToSkip(const Head& a_head)
		{
			if (!a_head.shader) {
				return "no shader, so the game never draws it";
			}
			if (a_head.kind == RawMaterial::Kind::kNone) {
				return "neither a lighting nor an effect shader";
			}
			if (std::isfinite(a_head.materialAlpha) && a_head.materialAlpha <= 0.0f) {
				return "invisible material";
			}
			return BrokenSkin(a_head) ? "broken skin" : nullptr;
		}

		// ---- what a pose changes ----

		Access ReadBones(const Head& a_head, const RE::BSFixedString& a_referenceBone, RawShape& a_out)
		{
			if (!a_head.bones) {
				return Access::kRead;
			}
			struct Bone
			{
				RE::NiTransform world;
				RE::NiTransform skinToBone;
				bool            found = false;
				bool            reference = false;
			};
			std::vector<Bone> bones(a_head.bones);
			auto* const       skin = a_head.skin;
			const auto        lock = [&] {
                auto* const section = compat::SkinLock(skin);
                return !section || TryEnterCriticalSection(section) != FALSE;
			};
			const auto unlock = [&] {
				if (auto* const section = compat::SkinLock(skin)) {
					LeaveCriticalSection(section);
				}
			};
			const auto access = GuardedLocked(lock, unlock, [&] {
				for (std::uint32_t i = 0; i < a_head.bones; ++i) {
					auto&       bone = bones[i];
					auto* const object = skin->bones ? skin->bones[i] : nullptr;
					const auto* world = skin->boneWorldTransforms ? skin->boneWorldTransforms[i] : nullptr;
					if (!world && object) {
						world = &object->world;
					}
					if (world) {
						bone.world = *world;
						bone.found = true;
					}
					bone.skinToBone = compat::SkinToBone(a_head.skinData, i);
					bone.reference = object && !a_referenceBone.empty() && object->name == a_referenceBone;
				}
			});
			if (access != Access::kRead) {
				return access;
			}
			a_out.bones.reserve(bones.size());
			for (std::uint32_t i = 0; i < bones.size(); ++i) {
				const auto& bone = bones[i];
				a_out.bones.push_back({ bone.found ? std::optional(Convert(bone.world)) : std::nullopt, Convert(bone.skinToBone) });
				if (bone.reference && !a_out.referenceBone) {
					a_out.referenceBone = i;
				}
			}
			return Access::kRead;
		}

		// The game rewrites them on its own threads as a face talks. Its lock can't be tried, only
		// waited for, so nothing but the copy happens under it.
		Access ReadDynamicPositions(const Head& a_head, std::uint32_t a_count, RawShape& a_out)
		{
			std::vector<std::array<float, 4>> positions(a_count);
			auto&                             data = compat::DynamicData(a_head.dynamic);
			const std::size_t                 size = positions.size() * sizeof(positions[0]);
			auto* const                       to = positions.data();
			bool                              ready = false;
			const auto                        lock = [&] {
                data.lock.Lock();
                return true;
			};
			const auto access = GuardedLocked(lock, [&] { data.lock.Unlock(); }, [&] {
				if (data.dynamicData && data.dataSize >= size) {
					std::memcpy(to, data.dynamicData, size);
					ready = true;
				} });
			if (access == Access::kRead && ready) {
				a_out.dynamicPositions = std::move(positions);
			}
			return access;
		}

		Access ReadPose(const Head& a_head, const RE::BSFixedString& a_referenceBone, RawShape& a_out)
		{
			a_out.name = a_head.name.text;
			a_out.local = Convert(a_head.local);
			a_out.world = Convert(a_head.world);
			a_out.rootParentToSkin = Convert(a_head.rootParentToSkin);
			a_out.skinned = a_head.skin != nullptr;
			a_out.dynamic = a_head.dynamic != nullptr;
			a_out.trishapeVertexCount = a_head.vertices;
			a_out.vertexCount = a_head.skin ? a_head.partitionVertices : a_head.vertices;
			if (a_out.skinned) {
				if (const auto access = ReadBones(a_head, a_referenceBone, a_out); access != Access::kRead) {
					return access;
				}
			}
			return a_out.dynamic ? ReadDynamicPositions(a_head, a_out.vertexCount, a_out) : Access::kRead;
		}

		// ---- what stays the same between frames ----

		struct Totals
		{
			// False once the model as a whole is too big.
			[[nodiscard]] bool Add(std::size_t a_vertices, std::size_t a_indices)
			{
				if (vertices + a_vertices > MAX_TOTAL_VERTICES || indices + a_indices > MAX_TOTAL_INDICES) {
					return false;
				}
				vertices += a_vertices;
				indices += a_indices;
				return true;
			}

			// members
			std::size_t vertices = 0;
			std::size_t indices = 0;
		};

		constexpr auto UNREADABLE = "memory that can't be read";
		constexpr auto TOO_BIG = "over the limit for one model";

		// Each returns why the shape can't be used, or null.
		const char* CopySkinned(const Head& a_head, Totals& a_totals, RawShape& a_out, std::vector<std::string>& a_notes)
		{
			struct Part
			{
				const std::uint8_t*  vertices = nullptr;
				std::uint64_t        descriptor = 0;
				const std::uint16_t* indices = nullptr;
				const std::uint16_t* vertexMap = nullptr;
				std::uint32_t        mapped = 0;
				std::uint32_t        triangles = 0;
				bool                 strips = false;
				bool                 visible = true;
			};
			if (!a_out.vertexCount) {
				return "a skin without vertices";
			}
			std::vector<Part> parts(a_head.partitionCount);
			if (!Guarded([&] {
					for (std::uint32_t i = 0; i < a_head.partitionCount; ++i) {
						const auto& partition = a_head.partitions[i];
						auto&       part = parts[i];
						part.triangles = partition.triangles;
						part.strips = partition.strips != 0;
						part.indices = part.strips ? nullptr : partition.triList;
						part.vertexMap = partition.vertexMap;
						part.mapped = partition.vertices;
						if (const auto* buffer = partition.buffData) {
							part.vertices = buffer->rawVertexData;
							part.descriptor = std::bit_cast<std::uint64_t>(buffer->vertexDesc);
							// The GPU's list is made from this one, so it wins, and it always counts the whole array.
							if (buffer->rawIndexData) {
								part.indices = buffer->rawIndexData;
								part.vertexMap = nullptr;
							}
						}
					}
				})) {
				return UNREADABLE;
			}
			// Only a hint, so nothing is lost if it can't be read.
			std::ignore = Guarded([&] {
				if (auto* const dismember = netimmerse_cast<RE::BSDismemberSkinInstance*>(a_head.skin)) {
					const auto& data = compat::DismemberData(dismember);
					if (data.partitions && data.numPartitions == static_cast<std::int32_t>(a_head.partitionCount)) {
						for (std::uint32_t i = 0; i < a_head.partitionCount; ++i) {
							parts[i].visible = compat::Visible(data.partitions[i]);
						}
					}
				}
			});

			std::vector<const std::uint8_t*> copied;  // where each of the buffers came from
			std::size_t                      indexCount = 0;
			for (std::uint32_t i = 0; i < parts.size(); ++i) {
				const auto& part = parts[i];
				auto&       out = a_out.partitions.emplace_back();
				out.triangles = part.triangles;
				out.visible = part.visible;
				if (!part.triangles) {
					continue;
				}
				if (!part.indices) {
					a_notes.push_back(std::format("partition {} {}", i, part.strips ? "is made of strips" : "has no triangle list"));
					continue;
				}
				indexCount += part.triangles * 3u;
				if (indexCount > MAX_INDICES || !a_totals.Add(0, part.triangles * 3u)) {
					return TOO_BIG;
				}
				out.indices.resize(part.triangles * 3u);
				if (!Copy(out.indices.data(), part.indices, out.indices.size() * sizeof(std::uint16_t))) {
					return UNREADABLE;
				}
				if (part.vertexMap) {
					out.vertexMap.resize(part.mapped);
					if (!Copy(out.vertexMap.data(), part.vertexMap, out.vertexMap.size() * sizeof(std::uint16_t))) {
						out.vertexMap.clear();
					}
				}
				const auto stride = VertexStride(part.descriptor);
				if (!part.vertices || !stride) {
					a_notes.push_back(std::format("partition {} has no vertex data", i));
					continue;
				}
				// Normally all partitions share one array.
				for (out.buffer = 0; out.buffer < copied.size(); ++out.buffer) {
					if (copied[out.buffer] == part.vertices && a_out.buffers[out.buffer].descriptor == part.descriptor) {
						break;
					}
				}
				if (out.buffer == copied.size()) {
					if (!a_totals.Add(a_out.vertexCount, 0)) {
						return TOO_BIG;
					}
					copied.push_back(part.vertices);
					auto& buffer = a_out.buffers.emplace_back(part.descriptor);
					buffer.bytes.resize(std::size_t{ a_out.vertexCount } * stride);
					if (!Copy(buffer.bytes.data(), part.vertices, buffer.bytes.size())) {
						return UNREADABLE;
					}
				}
			}
			return nullptr;
		}

		const char* CopyUnskinned(RE::BSTriShape* a_shape, Totals& a_totals, RawShape& a_out)
		{
			const std::uint8_t*  vertices = nullptr;
			const std::uint16_t* indices = nullptr;
			std::uint64_t        descriptor = 0;
			std::size_t          vertexCount = 0, indexCount = 0;
			if (!Guarded([&] {
					const auto& geometry = compat::GeometryData(a_shape);
					const auto* buffer = geometry.rendererData;
					if (!buffer) {
						return;
					}
					vertices = buffer->rawVertexData;
					indices = buffer->rawIndexData;
					descriptor = std::bit_cast<std::uint64_t>(buffer->vertexDesc);
					if (!descriptor) {
						descriptor = std::bit_cast<std::uint64_t>(geometry.vertexDesc);
					}
					// The pointers carry no size. The GPU's buffers were made from the same data, so theirs bounds it.
					const auto limit = [](auto* a_buffer, std::size_t a_count, std::size_t a_size) -> std::size_t {
						if (!a_buffer || !a_size) {
							return a_count;
						}
						D3D11_BUFFER_DESC desc{};
						reinterpret_cast<ID3D11Buffer*>(a_buffer)->GetDesc(&desc);
						const std::size_t fits = desc.ByteWidth / a_size;
						return a_count ? (std::min)(a_count, fits) : fits;
					};
					const auto& counts = compat::ShapeData(a_shape);
					vertexCount = limit(buffer->vertexBuffer, counts.vertexCount, VertexStride(descriptor));
					indexCount = limit(buffer->indexBuffer, counts.triangleCount * std::size_t{ 3 }, sizeof(std::uint16_t));
				})) {
				return UNREADABLE;
			}
			if (!vertices || !indices) {
				return "its vertices are on the GPU only";
			}
			const auto stride = VertexStride(descriptor);
			indexCount -= indexCount % 3;
			if (!vertexCount || !indexCount || !stride) {
				return "no triangles";
			}
			if (vertexCount > MAX_VERTICES || indexCount > MAX_INDICES || !a_totals.Add(vertexCount, indexCount)) {
				return TOO_BIG;
			}
			a_out.vertexCount = static_cast<std::uint32_t>(vertexCount);
			auto& buffer = a_out.buffers.emplace_back(descriptor);
			buffer.bytes.resize(vertexCount * stride);
			auto& partition = a_out.partitions.emplace_back();
			partition.buffer = 0;
			partition.triangles = static_cast<std::uint32_t>(indexCount / 3);
			partition.indices.resize(indexCount);
			return Copy(buffer.bytes.data(), vertices, buffer.bytes.size()) && Copy(partition.indices.data(), indices, indexCount * sizeof(std::uint16_t)) ? nullptr : UNREADABLE;
		}

		// ---- the material ----

		struct Texture
		{
			void Read(RE::NiSourceTexture* a_texture, const char* a_fallbackPath = nullptr)
			{
				if (a_texture) {
					path.Read(a_texture->name.c_str());
					if (auto* const data = a_texture->rendererTexture; data && data->resourceView) {
						auto* const resource = reinterpret_cast<ID3D11ShaderResourceView*>(data->resourceView);
						resource->AddRef();
						view = resource;
					}
				}
				if (!path.text[0]) {
					path.Read(a_fallbackPath);
				}
			}

			// members
			Text                      path;
			ID3D11ShaderResourceView* view = nullptr;  // with a reference of its own
		};

		struct Textures
		{
			Texture diffuse, normal, faceTint, detail, envMap, envMask, glow, surface, palette;
		};

		// Without what allocates or has a destructor, which a guarded read must not touch.
		struct Numbers
		{
			std::int32_t         feature = 0;
			std::uint64_t        flags = 0;
			float                propertyAlpha = 1.0f;
			bool                 hasAlphaProperty = false;
			std::uint16_t        alphaFlags = 0;
			std::uint8_t         alphaThreshold = 0;
			std::array<float, 2> uvOffset{}, uvScale{};
			float                materialAlpha = 1.0f, specularPower = 1.0f, specularScale = 1.0f, emissiveScale = 0.0f, envScale = 0.0f, effectScale = 1.0f;
			bool                 truePbr = false;
			float                roughnessScale = 1.0f, specularLevel = 0.04f;
			bool                 emits = false;
			std::array<float, 3> emissive{}, tint{ 1.0f, 1.0f, 1.0f };
			std::array<float, 4> effectColour{}, falloff{};
		};

		void ReadLighting(RE::BSLightingShaderProperty* a_property, Numbers& a_out, Textures& a_textures)
		{
			auto* const material = static_cast<RE::BSLightingShaderMaterialBase*>(a_property->material);
			a_out.feature = static_cast<std::int32_t>(material->GetFeature());
			a_out.materialAlpha = material->materialAlpha;
			a_out.specularPower = material->specularPower;
			a_out.specularScale = material->specularColorScale;
			a_out.emissiveScale = a_property->emissiveMult;
			if (a_property->emissiveColor) {
				a_out.emits = true;
				a_out.emissive = Convert(*a_property->emissiveColor);
			}
			using Slot = RE::BSTextureSet::Texture;
			auto* const set = material->textureSet.get();
			a_textures.diffuse.Read(material->diffuseTexture.get(), set ? set->GetTexturePath(Slot::kDiffuse) : nullptr);
			a_textures.normal.Read(material->normalTexture.get(), set ? set->GetTexturePath(Slot::kNormal) : nullptr);
			if (detail::TruePbr pbr; detail::ReadTruePbr(material, pbr)) {
				a_out.truePbr = true;
				a_out.roughnessScale = pbr.roughnessScale;
				a_out.specularLevel = pbr.specularLevel;
				a_out.specularPower = a_out.specularScale = 1.0f;  // they hold the two above
				a_textures.surface.Read(pbr.rmaos);
				return;
			}
			if (a_property->flags.any(ShaderFlag::kModelSpaceNormals)) {
				a_textures.surface.Read(material->specularBackLightingTexture.get());
			}
			const auto environment = [&](auto* a_material) {
				a_textures.envMap.Read(a_material->envTexture.get());
				a_textures.envMask.Read(a_material->envMaskTexture.get());
				a_out.envScale = a_material->envMapScale;
			};
			switch (material->GetFeature()) {
			case Feature::kEnvironmentMap:
				environment(static_cast<RE::BSLightingShaderMaterialEnvmap*>(material));
				break;
			case Feature::kEye:
				environment(static_cast<RE::BSLightingShaderMaterialEye*>(material));
				break;
			case Feature::kGlowMap:
				a_textures.glow.Read(static_cast<RE::BSLightingShaderMaterialGlowmap*>(material)->glowTexture.get());
				break;
			case Feature::kFaceGen:
				a_textures.faceTint.Read(static_cast<RE::BSLightingShaderMaterialFacegen*>(material)->tintTexture.get());
				a_textures.detail.Read(static_cast<RE::BSLightingShaderMaterialFacegen*>(material)->detailTexture.get());
				break;
			case Feature::kFaceGenRGBTint:
				a_out.tint = Convert(static_cast<RE::BSLightingShaderMaterialFacegenTint*>(material)->tintColor);
				break;
			case Feature::kHairTint:
				a_out.tint = Convert(static_cast<RE::BSLightingShaderMaterialHairTint*>(material)->tintColor);
				break;
			default:
				break;
			}
		}

		void ReadEffect(RE::BSEffectShaderMaterial* a_material, Numbers& a_out, Textures& a_textures)
		{
			const auto& colour = a_material->baseColor;
			a_out.effectColour = { colour.red, colour.green, colour.blue, colour.alpha };
			a_out.effectScale = a_material->baseColorScale;
			a_out.falloff = { a_material->falloffStartAngle, a_material->falloffStopAngle, a_material->falloffStartOpacity, a_material->falloffStopOpacity };
			a_textures.diffuse.Read(a_material->sourceTexture.get(), a_material->sourceTexturePath.c_str());
			a_textures.palette.Read(a_material->greyscaleTexture.get(), a_material->greyscaleTexturePath.c_str());
		}
	}

	std::optional<RawMaterial> ReadMaterial(RE::NiProperty* a_shader, RE::NiProperty* a_alpha)
	{
		Numbers    in;
		Textures   textures;
		auto       kind = RawMaterial::Kind::kNone;
		const bool read = Guarded([&] {
			auto* const property = netimmerse_cast<RE::BSShaderProperty*>(a_shader);
			kind = KindOf(property);
			if (kind == RawMaterial::Kind::kNone) {
				return;
			}
			const auto* material = property->material;
			in.flags = property->flags.underlying();
			in.propertyAlpha = property->alpha;
			in.uvOffset = { material->texCoordOffset[0].x, material->texCoordOffset[0].y };
			in.uvScale = { material->texCoordScale[0].x, material->texCoordScale[0].y };
			if (const auto* alpha = netimmerse_cast<RE::NiAlphaProperty*>(a_alpha)) {
				in.hasAlphaProperty = true;
				in.alphaFlags = alpha->alphaFlags;
				in.alphaThreshold = alpha->alphaThreshold;
			}
			if (kind == RawMaterial::Kind::kEffect) {
				ReadEffect(static_cast<RE::BSEffectShaderMaterial*>(property->material), in, textures);
			} else {
				ReadLighting(static_cast<RE::BSLightingShaderProperty*>(property), in, textures);
			}
		});

		RawMaterial result;
		// Taken over after a fault too, or the references would be lost.
		const auto take = [](const Texture& a_texture) {
			RawTexture texture;
			*texture.view.Put() = a_texture.view;
			texture.path = a_texture.path.text;
			return texture;
		};
		result.diffuse = take(textures.diffuse);
		result.normal = take(textures.normal);
		result.faceTint = take(textures.faceTint);
		result.detail = take(textures.detail);
		result.envMap = take(textures.envMap);
		result.envMask = take(textures.envMask);
		result.glow = take(textures.glow);
		result.surface = take(textures.surface);
		result.palette = take(textures.palette);

		result.kind = kind;
		result.feature = in.feature;
		result.flags = in.flags;
		result.propertyAlpha = in.propertyAlpha;
		result.hasAlphaProperty = in.hasAlphaProperty;
		result.alphaFlags = in.alphaFlags;
		result.alphaThreshold = in.alphaThreshold;
		result.uvOffset = in.uvOffset;
		result.uvScale = in.uvScale;
		result.materialAlpha = in.materialAlpha;
		result.specularPower = in.specularPower;
		result.specularScale = in.specularScale;
		result.emissive = in.emits ? std::optional(in.emissive) : std::nullopt;
		result.emissiveScale = in.emissiveScale;
		result.tint = in.tint;
		result.envScale = in.envScale;
		result.truePbr = in.truePbr;
		result.roughnessScale = in.roughnessScale;
		result.specularLevel = in.specularLevel;
		result.effectColour = in.effectColour;
		result.effectScale = in.effectScale;
		result.falloff = in.falloff;
		return read && kind != RawMaterial::Kind::kNone ? std::optional(std::move(result)) : std::nullopt;
	}

	struct Capture::State
	{
		struct Node
		{
			RE::NiPointer<RE::NiAVObject> object;
			unsigned                      depth = 0;
			bool                          face = false;
		};
		// A shape whose pose is read and whose bytes are not.
		struct Found
		{
			RE::NiPointer<RE::BSTriShape> shape;
			RawShape                      raw;
			RE::NiPointer<RE::BSTriShape> source;
			RawShape                      rawSource;
		};

		State(RE::NiAVObject* a_model, const CaptureOptions& a_options) :
			options(a_options), root(a_model), sourceRoot(a_options.geometrySource), sourceNode(a_options.geometrySourceNode.c_str()), referenceBone(a_options.geometryReferenceBone.c_str()) {}

		void Skip(std::string a_name, std::string a_reason) { skipped.push_back({ std::move(a_name), std::move(a_reason) }); }

		// (Again) from the root.
		[[nodiscard]] bool Start()
		{
			pending.clear();
			seen.clear();
			found.clear();
			skipped.clear();
			sourceMatches = 0;

			RE::NiTransform world;
			if (!root || !Guarded([&] {
					world = root->world;
					live = root->parent != nullptr;
				}) ||
			    !(std::abs(world.scale) >= 1e-6f)) {
				return false;
			}
			toModel = Convert(world.Invert());
			source = sourceRoot;
			if (sourceRoot && !sourceNode.empty()) {
				RE::NiAVObject* node = nullptr;
				source.reset();
				if (Guarded([&] { node = sourceRoot->GetObjectByName(sourceNode); })) {
					source.reset(node);
				}
			}
			pending.push_back({ root });
			return started = true;
		}

		// kBusy: a skeleton is in use, so the same node is due again.
		[[nodiscard]] Access Visit(const Node& a_node)
		{
			auto* const     object = a_node.object.get();
			Text            name;
			bool            culled = false, geometry = false, face = false;
			RE::BSTriShape* shape = nullptr;
			RE::NiNode*     node = nullptr;
			std::uint32_t   childCount = 0;
			if (!Guarded([&] {
					name.Read(object->name.c_str());
					culled = object->GetAppCulled();
					shape = object->AsTriShape();
					geometry = object->AsGeometry() != nullptr;
					node = object->AsNode();
					face = netimmerse_cast<RE::BSFaceGenNiNode*>(object) != nullptr;
					childCount = node ? compat::Children(node).capacity() : 0;
				})) {
				Skip(name.text, UNREADABLE);
				return Access::kFault;
			}
			if (culled && !(options.ignoreRootCulled && a_node.depth == 0)) {
				if (a_node.depth == 0) {
					Skip(name.text, "the whole model is hidden");
				}
				return Access::kRead;
			}
			if (shape) {
				return Find(shape, a_node.face || face);
			}
			if (geometry) {
				Skip(name.text, "not a triangle shape");
				return Access::kRead;
			}
			if (!node || !childCount) {
				return Access::kRead;
			}
			if (a_node.depth >= MAX_DEPTH) {
				Skip(name.text, "nested too deeply");
				return Access::kRead;
			}

			std::vector<RE::NiAVObject*> children(childCount);
			const bool                   read = Guarded([&] {
                const auto* const first = compat::Children(node).begin();
                for (std::uint32_t i = 0; i < childCount; ++i) {
                    if (auto* const child = first[i].get()) {
                        child->IncRefCount();
                        children[i] = child;
                    }
                }
            });
			// Backwards, so that they come off the stack in their order.
			for (auto* const child : children | std::views::reverse) {
				if (child) {
					pending.push_back({ RE::NiPointer<RE::NiAVObject>(child), a_node.depth + 1, a_node.face || face });
					child->DecRefCount();
				}
			}
			if (!read) {
				Skip(name.text, "a child in memory that can't be read");
			}
			return Access::kRead;
		}

		[[nodiscard]] Access Find(RE::BSTriShape* a_shape, bool a_face)
		{
			Head head;
			if (!ReadHead(a_shape, head)) {
				Skip(head.name.text, UNREADABLE);
				return Access::kFault;
			}
			if (const auto* reason = ReasonToSkip(head)) {
				Skip(head.name.text, reason);
				return Access::kRead;
			}
			if (found.size() >= MAX_SHAPES) {
				Skip(head.name.text, TOO_BIG);
				return Access::kRead;
			}
			Found shape;
			shape.shape.reset(a_shape);
			shape.raw.faceBranch = a_face;
			shape.raw.toModel = toModel;
			shape.raw.material.kind = head.kind;
			const auto access = ReadPose(head, referenceBone, shape.raw);
			if (access == Access::kBusy) {
				return access;
			}
			if (access == Access::kFault) {
				Skip(head.name.text, UNREADABLE);
				return access;
			}
			if (source && head.dynamic && head.skin && head.name.text[0]) {
				if (FindSource(a_shape, shape) == Access::kBusy) {
					return Access::kBusy;
				}
				sourceMatches += shape.source != nullptr;
			}
			found.push_back(std::move(shape));
			return Access::kRead;
		}

		// A source that can't be read costs only itself.
		[[nodiscard]] Access FindSource(RE::BSTriShape* a_target, Found& a_out)
		{
			RE::BSTriShape* shape = nullptr;
			Head            head;
			if (!Guarded([&] {
					auto* const object = source->GetObjectByName(a_target->name);
					shape = object ? object->AsTriShape() : nullptr;
				}) ||
			    !shape || !ReadHead(shape, head) || !head.skin || BrokenSkin(head)) {
				return Access::kRead;
			}
			const auto access = ReadPose(head, referenceBone, a_out.rawSource);
			if (access == Access::kRead) {
				a_out.source.reset(shape);
			}
			return access;
		}

		void Finish(Found& a_found)
		{
			auto&                    raw = a_found.raw;
			std::vector<std::string> notes;
			const auto               bytes = [&](RE::BSTriShape* a_shape, RawShape& a_out, std::vector<std::string>& a_notes) -> const char* {
                // Read again: the game may have replaced the skin since the pose was read.
                Head head;
                if (!ReadHead(a_shape, head)) {
                    return UNREADABLE;
                }
                if ((head.skin != nullptr) != a_out.skinned || (head.skin && (BrokenSkin(head) || head.partitionVertices != a_out.vertexCount || head.bones != a_out.bones.size()))) {
                    return "changed while it was captured";
                }
                // The source's material isn't used, so its kind was never noted.
                if (&a_out == &raw && head.kind != raw.material.kind) {
                    return "changed while it was captured";
                }
                return head.skin ? CopySkinned(head, totals, a_out, a_notes) : CopyUnskinned(a_shape, totals, a_out);
			};
			if (const auto* reason = bytes(a_found.shape.get(), raw, notes)) {
				Skip(raw.name, reason);
				return;
			}
			RE::NiProperty*            shader = nullptr;
			RE::NiProperty*            alpha = nullptr;
			std::optional<RawMaterial> material;
			if (Guarded([&] {
					const auto& geometry = compat::GeometryData(a_found.shape.get());
					shader = geometry.shaderProperty.get();
					alpha = geometry.alphaProperty.get();
				})) {
				material = ReadMaterial(shader, alpha);
			}
			if (!material) {
				Skip(raw.name, UNREADABLE);
				return;
			}
			raw.material = std::move(*material);
			for (auto& note : notes) {
				Skip(raw.name, std::move(note));
			}
			if (a_found.source) {
				std::vector<std::string> ignored;
				if (!bytes(a_found.source.get(), a_found.rawSource, ignored)) {
					raw.source = std::make_shared<const RawShape>(std::move(a_found.rawSource));
				}
			}
			shapes.push_back(std::move(raw));
		}

		// members
		CaptureOptions                            options;
		RE::NiPointer<RE::NiAVObject>             root;
		RE::NiPointer<RE::NiAVObject>             sourceRoot;
		RE::NiPointer<RE::NiAVObject>             source;  // sourceRoot or its named child
		RE::BSFixedString                         sourceNode;
		RE::BSFixedString                         referenceBone;
		bool                                      started = false;
		bool                                      live = false;
		std::optional<Progress>                   result;
		Transform                                 toModel;
		std::vector<Node>                         pending;
		std::unordered_set<const RE::NiAVObject*> seen;
		std::vector<Found>                        found;
		std::size_t                               finished = 0;  // of found
		std::size_t                               sourceMatches = 0;
		Totals                                    totals;
		std::vector<RawShape>                     shapes;
		std::vector<SkippedShape>                 skipped;
	};

	Capture::Capture(RE::NiAVObject* a_model, const CaptureOptions& a_options) :
		state(std::make_unique<State>(a_model, a_options)) {}
	Capture::Capture(Capture&&) noexcept = default;
	Capture& Capture::operator=(Capture&&) noexcept = default;
	Capture::~Capture() = default;

	std::vector<RawShape> Capture::Take() { return state && state->result ? std::exchange(state->shapes, {}) : std::vector<RawShape>{}; }
	std::size_t           Capture::SourceMatches() const { return state ? state->sourceMatches : 0; }

	const std::vector<SkippedShape>& Capture::Skipped() const
	{
		static const std::vector<SkippedShape> none;
		return state ? state->skipped : none;
	}

	Progress Capture::Step()
	{
		if (!state) {
			return Progress::kFailed;
		}
		auto& s = *state;
		if (s.result) {
			return *s.result;
		}
		// Keeps the render thread off the buffers.
		const TryRendererLock lock;
		if (!lock) {
			return Progress::kBusy;
		}
		const auto deadline = Clock::now() + s.options.budget;
		if (!s.started && !s.Start()) {
			return *(s.result = Progress::kFailed);
		}

		for (unsigned nodes = 0; !s.pending.empty(); ++nodes) {
			if (!s.live && nodes && (nodes >= NODES_PER_STEP || s.found.size() - s.finished >= SHAPES_PER_STEP || Clock::now() >= deadline)) {
				break;
			}
			const auto node = std::move(s.pending.back());
			s.pending.pop_back();
			if (s.seen.size() >= MAX_NODES) {
				s.Skip("", std::format("{} objects are not looked at: too many in one model", s.pending.size() + 1));
				s.pending.clear();
				break;
			}
			if (!s.seen.insert(node.object.get()).second) {
				s.Skip("", "an object that is in the model twice");
				continue;
			}
			if (s.Visit(node) == Access::kBusy) {
				if (s.live) {
					s.started = false;  // one pose for all, so all of them again
				} else {
					s.seen.erase(node.object.get());
					s.pending.push_back(node);
				}
				return Progress::kBusy;
			}
		}

		for (unsigned shapes = 0; s.finished < s.found.size(); ++shapes) {
			if (shapes >= SHAPES_PER_STEP || (shapes && Clock::now() >= deadline)) {
				return Progress::kBusy;
			}
			s.Finish(s.found[s.finished]);
			s.found[s.finished++] = {};
		}
		if (!s.pending.empty()) {
			return Progress::kBusy;
		}
		// Nothing of the game is needed any more.
		s.root.reset();
		s.sourceRoot.reset();
		s.source.reset();
		s.found.clear();
		s.seen.clear();
		return *(s.result = Progress::kDone);
	}
}
