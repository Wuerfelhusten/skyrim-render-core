#include "render/Decode.h"

#include "D3D.h"

#include <DirectXPackedVector.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>
#include <limits>

namespace render
{
	namespace
	{
		using Point = std::array<float, 3>;

		Point Turn(const Transform& a_transform, const Point& a_vector)
		{
			const auto& r = a_transform.rotate;
			const auto& [x, y, z] = a_vector;
			return { r[0] * x + r[1] * y + r[2] * z, r[3] * x + r[4] * y + r[5] * z, r[6] * x + r[7] * y + r[8] * z };
		}

		Point operator*(const Transform& a_transform, const Point& a_point)
		{
			auto result = Turn(a_transform, a_point);
			for (int i = 0; i < 3; ++i) {
				result[i] = result[i] * a_transform.scale + a_transform.translate[i];
			}
			return result;
		}

		Transform operator*(const Transform& a_left, const Transform& a_right)
		{
			Transform result;
			for (int row = 0; row < 3; ++row) {
				for (int column = 0; column < 3; ++column) {
					result.rotate[row * 3 + column] = a_left.rotate[row * 3] * a_right.rotate[column] + a_left.rotate[row * 3 + 1] * a_right.rotate[3 + column] +
					                                  a_left.rotate[row * 3 + 2] * a_right.rotate[6 + column];
				}
			}
			result.translate = a_left * a_right.translate;
			result.scale = a_left.scale * a_right.scale;
			return result;
		}

		Transform Inverse(const Transform& a_transform)
		{
			const auto& r = a_transform.rotate;
			Transform   result{ { r[0], r[3], r[6], r[1], r[4], r[7], r[2], r[5], r[8] }, {}, 1.0f / a_transform.scale };
			const auto& t = a_transform.translate;
			result.translate = result * Point{ -t[0], -t[1], -t[2] };
			return result;
		}

		template <class T>
		T Read(const std::uint8_t* a_bytes)
		{
			T value;
			std::memcpy(&value, a_bytes, sizeof(T));
			return value;
		}

		float Half(const std::uint8_t* a_bytes) { return DirectX::PackedVector::XMConvertHalfToFloat(Read<std::uint16_t>(a_bytes)); }

		// BSGraphics::Vertex::Attribute
		enum Attribute : std::uint32_t
		{
			kPosition = 0,
			kUV = 1,
			kNormal = 3,
			kColour = 5,
			kSkinning = 6,
			kEyeData = 8,
		};

		// Where each attribute lies in a vertex; none if the shape has it not, or it would reach past the vertex.
		struct Layout
		{
			explicit Layout(std::uint64_t a_descriptor) :
				stride(VertexStride(a_descriptor))
			{
				const auto offset = [&](std::uint32_t a_attribute) { return static_cast<std::uint32_t>(a_descriptor >> (4 * a_attribute + 2) & 0x3C); };
				const auto find = [&](Attribute a_attribute, std::uint32_t a_size) -> std::optional<std::uint32_t> {
					const auto at = offset(a_attribute);
					return (a_descriptor >> (44 + a_attribute) & 1) && at + a_size <= stride ? std::optional(at) : std::nullopt;
				};
				// Three floats if the next attribute leaves room for them, else halves. The full
				// precision flag can't be trusted: ordinary SE shapes have floats without it.
				auto next = stride;
				for (std::uint32_t attribute = kUV; attribute <= kEyeData; ++attribute) {
					if (attribute != 7 && offset(attribute) > offset(kPosition)) {
						next = std::min(next, offset(attribute));
					}
				}
				fullPosition = next >= offset(kPosition) + 12;
				position = find(kPosition, fullPosition ? 12 : 6);
				uv = find(kUV, 4);
				normal = find(kNormal, 4);
				colour = find(kColour, 4);
				skinning = find(kSkinning, 12);
			}

			[[nodiscard]] Point Position(const std::uint8_t* a_vertex) const
			{
				const auto* p = a_vertex + *position;
				return fullPosition ? Read<Point>(p) : Point{ Half(p), Half(p + 2), Half(p + 4) };
			}

			// members
			std::uint32_t                stride;
			std::optional<std::uint32_t> position;
			std::optional<std::uint32_t> uv;
			std::optional<std::uint32_t> normal;
			std::optional<std::uint32_t> colour;
			std::optional<std::uint32_t> skinning;
			bool                         fullPosition = false;
		};

		std::uint32_t CountIn(const RawVertices& a_buffer, const RawShape& a_shape)
		{
			const auto stride = VertexStride(a_buffer.descriptor);
			return stride ? static_cast<std::uint32_t>(std::min<std::size_t>(a_shape.vertexCount, a_buffer.bytes.size() / stride)) : 0;
		}

		// ---- the geometry source ----

		bool SameTriangles(const RawShape& a_left, const RawShape& a_right)
		{
			return a_left.vertexCount == a_right.vertexCount && std::ranges::equal(a_left.partitions, a_right.partitions, [](const auto& a_l, const auto& a_r) {
					   return a_l.triangles == a_r.triangles && a_l.indices.size() == a_l.triangles * 3u && a_l.indices == a_r.indices;
				   });
		}

		Transform ReferenceSpace(const RawShape& a_shape)
		{
			const auto space = a_shape.local * a_shape.rootParentToSkin;
			return a_shape.referenceBone && *a_shape.referenceBone < a_shape.bones.size() ? space * a_shape.bones[*a_shape.referenceBone].skinToBone : space;
		}

		// Empty where the source doesn't fit, so that the shape keeps its own positions.
		std::vector<std::array<float, 4>> SourcePositions(const RawShape& a_target)
		{
			const auto* source = a_target.source.get();
			const auto  count = a_target.trishapeVertexCount;
			if (!source || a_target.name.empty() || !a_target.dynamic || !a_target.skinned || !source->skinned || !count ||
			    count != source->trishapeVertexCount || count != a_target.vertexCount || !SameTriangles(a_target, *source)) {
				return {};
			}
			std::vector<std::array<float, 4>> positions;
			if (source->dynamic) {
				if (source->dynamicPositions.size() < count) {
					return {};
				}
				positions.assign(source->dynamicPositions.begin(), source->dynamicPositions.begin() + count);
			} else {
				if (source->partitions.empty() || source->partitions[0].buffer >= source->buffers.size()) {
					return {};
				}
				const auto&  buffer = source->buffers[source->partitions[0].buffer];
				const Layout layout(buffer.descriptor);
				if (!layout.position || CountIn(buffer, *source) < count) {
					return {};
				}
				positions.reserve(count);
				for (std::uint32_t i = 0; i < count; ++i) {
					const auto p = layout.Position(buffer.bytes.data() + static_cast<std::size_t>(i) * layout.stride);
					positions.push_back({ p[0], p[1], p[2], 0.0f });
				}
			}
			const auto space = ReferenceSpace(a_target);
			if (!(std::abs(space.scale) >= 1e-6f)) {
				return {};
			}
			const auto toTarget = Inverse(space) * ReferenceSpace(*source);
			for (auto& position : positions) {
				const auto p = toTarget * Point{ position[0], position[1], position[2] };
				// A source out there must not cost the shape. Written so that NaN fails.
				if (!std::ranges::all_of(p, [](float a_value) { return std::abs(a_value) <= Geometry::MAX_COORDINATE; })) {
					return {};
				}
				position = { p[0], p[1], p[2], 0.0f };
			}
			return positions;
		}

		// ---- triangles ----

		// Indices count the whole vertex array. Old data may count the partition's own vertex list
		// instead, which shows where an index isn't in that list although it is short enough for it.
		bool CountsVertexMap(const RawPartition& a_partition)
		{
			const auto& map = a_partition.vertexMap;
			if (map.empty() || std::ranges::any_of(a_partition.indices, [&](auto a_index) { return a_index >= map.size(); })) {
				return false;
			}
			std::vector<bool> listed(std::size_t{ std::numeric_limits<std::uint16_t>::max() } + 1);
			for (const auto vertex : map) {
				listed[vertex] = true;
			}
			return std::ranges::any_of(a_partition.indices, [&](auto a_index) { return !listed[a_index]; });
		}

		// ---- vertices ----

		class Poser
		{
		public:
			Poser(const RawShape& a_shape, Decoded& a_out) :
				shape(a_shape), out(a_out), placed(a_shape.toModel * a_shape.world), leads(a_shape.bones.size())
			{
				replaced = SourcePositions(a_shape);
				out.usedSource = !replaced.empty();
				// Hair takes its tint by its vertices' green, whether or not the flag is set.
				takesColour = (a_shape.material.kind == RawMaterial::Kind::kLighting && a_shape.material.feature == RawMaterial::kHairTint) ||
				              (a_shape.material.flags & RawMaterial::kVertexColours);
				bones.reserve(a_shape.bones.size());
				for (const auto& bone : a_shape.bones) {
					bones.push_back(bone.world ? std::optional(a_shape.toModel * (*bone.world * bone.skinToBone)) : std::nullopt);
				}
			}

			[[nodiscard]] bool HasPositions() const { return Moved().size() >= shape.vertexCount && shape.vertexCount; }

			// The index is the vertex's place in the game's whole array, which its bones and morphs share.
			Vertex Pose(const RawVertices& a_buffer, const Layout& a_layout, std::uint32_t a_index)
			{
				const auto*      bytes = a_buffer.bytes.data() + static_cast<std::size_t>(a_index) * a_layout.stride;
				const auto&      moved = Moved();
				const Point      raw = HasPositions() ? Point{ moved[a_index][0], moved[a_index][1], moved[a_index][2] } : a_layout.Position(bytes);
				const Transform* main = &placed;
				const auto       at = shape.skinned ? Skin(raw, bytes + *a_layout.skinning, main) : placed * raw;

				Vertex vertex{ at[0], at[1], at[2] };
				if (a_layout.uv) {
					vertex.u = Half(bytes + *a_layout.uv);
					vertex.v = Half(bytes + *a_layout.uv + 2);
				}
				if (a_layout.normal) {
					const auto* n = bytes + *a_layout.normal;
					const auto  turned = Turn(*main, { n[0] / 127.5f - 1.0f, n[1] / 127.5f - 1.0f, n[2] / 127.5f - 1.0f });
					const float length = std::sqrt(turned[0] * turned[0] + turned[1] * turned[1] + turned[2] * turned[2]);
					if (length > 1e-6f) {
						vertex.nx = turned[0] / length, vertex.ny = turned[1] / length, vertex.nz = turned[2] / length;
					} else {
						vertex.nz = 1.0f;
					}
				}
				if (a_layout.colour) {
					const auto* c = bytes + *a_layout.colour;
					if (takesColour) {
						vertex.r = c[0] / 255.0f, vertex.g = c[1] / 255.0f, vertex.b = c[2] / 255.0f;
					}
					vertex.a = c[3] / 255.0f;
				}
				return vertex;
			}

			// The rotation of the bone that leads most vertices, so that a model space normal map turns with the head.
			[[nodiscard]] const std::array<float, 9>& MainTurn() const
			{
				const auto lead = std::ranges::max_element(leads);
				return lead != leads.end() && *lead ? bones[lead - leads.begin()]->rotate : placed.rotate;
			}

		private:
			[[nodiscard]] const std::vector<std::array<float, 4>>& Moved() const { return replaced.empty() ? shape.dynamicPositions : replaced; }

			// Four half weights, then four bytes that count NiSkinData's bones directly. A partition's
			// own bone list plays no part: it belongs to the older, separate palette.
			Point Skin(const Point& a_raw, const std::uint8_t* a_skinning, const Transform*& a_main)
			{
				Point       sum{};
				float       total = 0.0f, heaviest = 0.0f;
				std::size_t lead = 0;
				for (int i = 0; i < 4; ++i) {
					const float weight = Half(a_skinning + i * 2);
					if (!std::isfinite(weight) || weight <= 1e-6f) {
						continue;
					}
					const std::size_t bone = a_skinning[8 + i];
					if (bone >= bones.size() || !bones[bone]) {
						++out.missingInfluences;
						continue;
					}
					const auto p = *bones[bone] * a_raw;
					for (int axis = 0; axis < 3; ++axis) {
						sum[axis] += p[axis] * weight;
					}
					total += weight;
					if (weight > heaviest) {
						heaviest = weight;
						lead = bone;
					}
				}
				if (total <= 0.0f) {
					++out.unposedVertices;
					return placed * a_raw;
				}
				++leads[lead];
				a_main = &*bones[lead];
				return { sum[0] / total, sum[1] / total, sum[2] / total };
			}

			// members
			const RawShape&                       shape;
			Decoded&                              out;
			Transform                             placed;
			std::vector<std::optional<Transform>> bones;
			std::vector<std::uint32_t>            leads;
			std::vector<std::array<float, 4>>     replaced;
			bool                                  takesColour = false;
		};

		bool Pending(const RawTexture& a_texture) { return !a_texture.view && !a_texture.path.empty(); }

		// Only of the textures that this look draws.
		bool Pending(const RawMaterial& a_in, Look a_look)
		{
			if (Pending(a_in.diffuse)) {
				return true;
			}
			if (a_in.kind == RawMaterial::Kind::kEffect) {
				return (a_in.flags & RawMaterial::kPaletteColour) && Pending(a_in.palette);
			}
			const bool face = a_look == Look::kPortrait && a_in.feature == RawMaterial::kFaceGen;
			return Pending(a_in.normal) || Pending(a_in.envMap) || Pending(a_in.envMask) || Pending(a_in.surface) || (face && (Pending(a_in.faceTint) || Pending(a_in.detail))) ||
			       (a_in.Emits() && Pending(a_in.glow));
		}
	}

	std::uint32_t VertexStride(std::uint64_t a_descriptor)
	{
		if (const auto stride = static_cast<std::uint32_t>(a_descriptor & 15) * 4) {
			return stride;
		}
		// VertexDesc::GetSize(): by the flags, a position counting 16 bytes.
		const auto has = [&](std::uint32_t a_attribute) { return static_cast<std::uint32_t>(a_descriptor >> (44 + a_attribute) & 1); };
		return has(kPosition) * 16 + has(kUV) * 4 + has(2) * 4 + has(kNormal) * (4 + has(4) * 4) + has(kColour) * 4 + has(kSkinning) * 12 + has(kEyeData) * 4;
	}

	std::expected<Decoded, DecodeError> Decode(const RawShape& a_shape, const DecodeOptions& a_options)
	{
		Decoded out;
		auto    material = DecodeMaterial(a_shape.material, a_options.look);
		if (!material) {
			return std::unexpected(DecodeError{ "neither a lighting nor an effect shader" });
		}
		out.material = std::move(*material);
		out.texturesPending = Pending(a_shape.material, a_options.look);
		if (a_options.skinCountsAsFace && a_shape.faceBranch && a_shape.material.kind == RawMaterial::Kind::kLighting && a_shape.material.feature == RawMaterial::kFaceGenRGBTint) {
			out.material.faceGen = true;
		}
		// Its texture is what shapes a see-through layer; without it a beard would be a solid patch.
		if (a_options.look == Look::kPortrait && out.material.useAlpha && !out.material.diffuse && !out.material.effect) {
			return std::unexpected(DecodeError{ "see-through, but its texture isn't loaded", Pending(a_shape.material.diffuse) });
		}

		// Partitions normally share one buffer. Copies of it are taken for the same, so that a vertex is posed once.
		std::vector<std::uint32_t> bufferOf(a_shape.buffers.size());
		for (std::uint32_t i = 0; i < bufferOf.size(); ++i) {
			const auto same = std::ranges::find_if(a_shape.buffers.begin(), a_shape.buffers.begin() + i, [&](const auto& a_other) {
				return a_other.descriptor == a_shape.buffers[i].descriptor && a_other.bytes == a_shape.buffers[i].bytes;
			});
			bufferOf[i] = static_cast<std::uint32_t>(same - a_shape.buffers.begin());
		}

		constexpr auto                          UNUSED = ~0u;
		Poser                                   poser(a_shape, out);
		std::vector<Vertex>                     vertices;
		std::vector<std::uint32_t>              indices;
		std::vector<std::vector<std::uint32_t>> places(a_shape.buffers.size());  // in vertices, of each of a buffer's
		const char*                             problem = "no triangles";
		for (const auto& partition : a_shape.partitions) {
			if (partition.indices.empty() || partition.buffer >= bufferOf.size() || (a_options.hideInvisiblePartitions && !partition.visible)) {
				continue;
			}
			const auto&  buffer = a_shape.buffers[bufferOf[partition.buffer]];
			const Layout layout(buffer.descriptor);
			if (!layout.position && !poser.HasPositions()) {
				problem = "no vertex positions";
				continue;
			}
			if (a_shape.skinned && !layout.skinning) {
				problem = "skinned, but its vertices have no bones";
				continue;
			}
			const auto count = CountIn(buffer, a_shape);
			auto&      place = places[bufferOf[partition.buffer]];
			place.resize(count, UNUSED);
			const bool mapped = CountsVertexMap(partition);
			for (std::size_t t = 0; t + 2 < partition.indices.size(); t += 3) {
				std::array<std::uint32_t, 3> corners{ partition.indices[t], partition.indices[t + 1], partition.indices[t + 2] };
				if (mapped) {
					std::ranges::transform(corners, corners.begin(), [&](auto a_index) { return std::uint32_t{ partition.vertexMap[a_index] }; });
				}
				if (std::ranges::any_of(corners, [&](auto a_index) { return a_index >= count; })) {
					++out.droppedTriangles;
					continue;
				}
				// Only vertices that are used: garbage elsewhere in the array must not change the bounds.
				for (const auto corner : corners) {
					if (place[corner] == UNUSED) {
						place[corner] = static_cast<std::uint32_t>(vertices.size());
						vertices.push_back(poser.Pose(buffer, layout, corner));
					}
					indices.push_back(place[corner]);
				}
			}
		}
		if (indices.empty()) {
			return std::unexpected(DecodeError{ out.droppedTriangles ? std::format("all {} triangles point past the vertices", out.droppedTriangles) : problem });
		}

		out.material.normalTurn = poser.MainTurn();
		// The winding is judged by the stored normals even where they are thrown away afterwards.
		const bool windingFront = a_options.look != Look::kItem && WindingMatchesNormals(vertices, indices);
		if (a_options.recomputeNormals) {
			for (auto& vertex : vertices) {
				vertex.nx = vertex.ny = vertex.nz = 0.0f;
			}
		}
		auto geometry = Geometry::Build(std::move(vertices), std::move(indices));
		if (!geometry) {
			return std::unexpected(DecodeError{ "a vertex position is not finite or too far out" });
		}
		out.geometry = std::move(*geometry);
		out.geometry.windingFront = windingFront;
		return out;
	}

	std::optional<Mesh> Upload(ID3D11Device* a_device, const Decoded& a_shape)
	{
		Mesh mesh;
		static_cast<Material&>(mesh) = a_shape.material;
		if (!Upload(a_device, a_shape.geometry, mesh)) {
			return std::nullopt;
		}
		// Compared with the new buffer, not with a_device: an overlay may have wrapped that.
		for (const auto* view : { &mesh.diffuse, &mesh.faceTint, &mesh.detail, &mesh.normalMap, &mesh.glow, &mesh.envMap, &mesh.envMask, &mesh.palette, &mesh.surface }) {
			if (*view && !detail::OnDevice(mesh.vertexBuffer.Get(), view->Get())) {
				return std::nullopt;
			}
		}
		return mesh;
	}
}
