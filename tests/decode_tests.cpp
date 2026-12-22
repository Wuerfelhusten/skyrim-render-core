// From a shape's raw bytes to geometry: vertex layouts, bones, triangles, geometry sources; then drawn.
#include "Scenes.h"

#include "render/Async.h"
#include "render/Decode.h"
#include "render/Device.h"

#include <DirectXPackedVector.h>

#include <algorithm>
#include <cstring>
#include <limits>
#include <optional>

namespace
{
	using render::RawShape;
	using Point = std::array<float, 3>;

	constexpr float NOT_A_NUMBER = std::numeric_limits<float>::quiet_NaN();
	constexpr auto  NONE = std::nullopt;

	// What to write into one vertex, and at which offset each attribute lies.
	struct Corner
	{
		Point                       position{};
		std::array<float, 4>        weights{};
		std::array<std::uint8_t, 4> bones{};
		std::array<std::uint8_t, 4> normal{ 128, 128, 255, 0 };
		std::array<std::uint8_t, 4> colour{ 51, 102, 153, 204 };
		std::array<float, 2>        uv{ 0.25f, 0.75f };
	};
	struct Format
	{
		std::uint32_t                               stride;  // in the descriptor; the bytes use it too
		std::array<std::optional<std::uint32_t>, 9> offsets{};
		bool                                        half = false;
		std::uint32_t                               positionNibble = 0;

		[[nodiscard]] std::uint64_t Descriptor() const
		{
			std::uint64_t descriptor = stride / 4 | std::uint64_t{ positionNibble } << 4;
			for (std::uint32_t i = 0; i < offsets.size(); ++i) {
				if (offsets[i]) {
					descriptor |= 1ull << (44 + i) | std::uint64_t{ *offsets[i] / 4 } << (4 * i + 4);
				}
			}
			return descriptor;
		}
	};
	// Position (three floats and the bitangent's x), UV, normal, tangent, colour, skin: flags 0x5B and
	// a colour, as in an ordinary SE file, without the full precision flag.
	constexpr Format STATIC{ 44, { 0, 16, NONE, 20, 24, 28, 32 } };
	// A head: no positions of its own, and a nibble there that is no offset.
	constexpr Format DYNAMIC{ 24, { NONE, 0, NONE, 4, 8, NONE, 12 }, false, 4 };
	constexpr Format HALF{ 32, { 0, 8, NONE, 12, NONE, 16, 20 }, true };

	void Half(std::uint8_t* a_to, float a_value)
	{
		const auto half = DirectX::PackedVector::XMConvertFloatToHalf(a_value);
		std::memcpy(a_to, &half, 2);
	}

	render::RawVertices Pack(const Format& a_format, const std::vector<Corner>& a_corners)
	{
		render::RawVertices out{ a_format.Descriptor(), std::vector<std::uint8_t>(a_corners.size() * a_format.stride) };
		for (std::size_t i = 0; i < a_corners.size(); ++i) {
			const auto& corner = a_corners[i];
			auto* const bytes = out.bytes.data() + i * a_format.stride;
			const auto& at = a_format.offsets;
			if (at[0] && !a_format.half) {
				std::memcpy(bytes + *at[0], corner.position.data(), 12);
			} else if (at[0]) {
				for (int k = 0; k < 3; ++k) {
					Half(bytes + *at[0] + k * 2, corner.position[k]);
				}
			}
			if (at[1]) {
				Half(bytes + *at[1], corner.uv[0]);
				Half(bytes + *at[1] + 2, corner.uv[1]);
			}
			if (at[3]) {
				std::memcpy(bytes + *at[3], corner.normal.data(), 4);
			}
			if (at[5]) {
				std::memcpy(bytes + *at[5], corner.colour.data(), 4);
			}
			if (at[6]) {
				for (int k = 0; k < 4; ++k) {
					Half(bytes + *at[6] + k * 2, corner.weights[k]);
				}
				std::memcpy(bytes + *at[6] + 8, corner.bones.data(), 4);
			}
		}
		return out;
	}

	render::Transform Move(float a_x, float a_y, float a_z)
	{
		render::Transform result;
		result.translate = { a_x, a_y, a_z };
		return result;
	}

	render::RawPartition Partition(std::vector<std::uint16_t> a_indices, std::uint32_t a_buffer = 0)
	{
		render::RawPartition result;
		result.buffer = a_buffer;
		result.triangles = static_cast<std::uint32_t>(a_indices.size() / 3);
		result.indices = std::move(a_indices);
		return result;
	}

	const std::vector<Corner> SQUARE{ { { 0, 0, 0 } }, { { 4, 0, 0 } }, { { 4, 4, 0 } }, { { 0, 4, 0 } } };

	RawShape Plain(const Format& a_format, const std::vector<Corner>& a_corners = SQUARE, std::vector<std::uint16_t> a_indices = { 0, 1, 2, 0, 2, 3 })
	{
		RawShape shape;
		shape.name = "shape";
		shape.vertexCount = shape.trishapeVertexCount = static_cast<std::uint32_t>(a_corners.size());
		shape.buffers.push_back(Pack(a_format, a_corners));
		shape.partitions.push_back(Partition(std::move(a_indices)));
		shape.material.kind = render::RawMaterial::Kind::kLighting;
		return shape;
	}

	// Each vertex wholly on the bone of the same number; bone b moves by 100 * b.
	RawShape Skinned(const Format& a_format, std::size_t a_bones = 4)
	{
		auto corners = SQUARE;
		for (std::uint8_t i = 0; i < corners.size(); ++i) {
			corners[i].weights = { 1.0f };
			corners[i].bones = { i };
		}
		auto shape = Plain(a_format, corners);
		shape.skinned = true;
		for (std::size_t b = 0; b < a_bones; ++b) {
			shape.bones.push_back({ Move(100.0f * b, 0, 0), {} });
		}
		return shape;
	}

	bool Near(float a_a, float a_b) { return std::abs(a_a - a_b) < 1e-3f; }
	bool At(const render::Vertex& a_vertex, const Point& a_point) { return Near(a_vertex.px, a_point[0]) && Near(a_vertex.py, a_point[1]) && Near(a_vertex.pz, a_point[2]); }

	// Vertices come out in the order the triangles first use them.
	bool Positions(const std::expected<render::Decoded, render::DecodeError>& a_result, const std::vector<Point>& a_points)
	{
		return a_result && std::ranges::equal(a_result->geometry.vertices, a_points, At);
	}

	void Layouts()
	{
		auto       shape = Plain(STATIC);
		const auto full = render::Decode(shape);
		Check((shape.buffers[0].descriptor >> 44 & 0x7FF) == 0x7B && render::VertexStride(shape.buffers[0].descriptor) == 44, "the descriptor under test");
		Check(Positions(full, { { 0, 0, 0 }, { 4, 0, 0 }, { 4, 4, 0 }, { 0, 4, 0 } }), "full positions without the full precision flag");
		Require(full.has_value(), "static shape");
		const auto& v = full->geometry.vertices[0];
		Check(v.u == 0.25f && v.v == 0.75f && v.nz > 0.99f, "uv and normal");
		Check(v.r == 1.0f && v.g == 1.0f && Near(v.a, 0.8f), "vertex colours only if the shader takes them, their alpha always");
		Check(full->geometry.windingFront && full->geometry.max[0] == 4.0f, "winding and bounds");

		shape.material.flags = render::RawMaterial::kVertexColours;
		Check(Near(render::Decode(shape)->geometry.vertices[0].r, 0.2f), "vertex colours by flag");
		shape.material.flags = 0;
		shape.material.feature = render::RawMaterial::kHairTint;
		Check(Near(render::Decode(shape)->geometry.vertices[0].g, 0.4f), "hair always takes its vertex colours");

		Check(Positions(render::Decode(Plain(HALF)), { { 0, 0, 0 }, { 4, 0, 0 }, { 4, 4, 0 }, { 0, 4, 0 } }), "half positions");
		Check(Positions(render::Decode(Plain({ 16, { 0, 12 } })), { { 0, 0, 0 }, { 4, 0, 0 }, { 4, 4, 0 }, { 0, 4, 0 } }), "full positions with nothing behind them");

		auto head = Plain(DYNAMIC);
		head.dynamic = true;
		Check(!render::Decode(head), "no positions at all");
		head.dynamicPositions = { { 1, 0, 0, 9 }, { 2, 0, 0, 9 }, { 2, 3, 0, 9 } };
		Check(!render::Decode(head), "too few dynamic positions");
		head.dynamicPositions.push_back({ 1, 3, 0, 9 });
		Check(Positions(render::Decode(head), { { 1, 0, 0 }, { 2, 0, 0 }, { 2, 3, 0 }, { 1, 3, 0 } }), "dynamic positions without VF_VERTEX");
		auto both = Plain(STATIC);
		both.dynamicPositions = head.dynamicPositions;
		Check(Positions(render::Decode(both), { { 1, 0, 0 }, { 2, 0, 0 }, { 2, 3, 0 }, { 1, 3, 0 } }), "dynamic positions replace the buffer's");

		// A stride nibble of zero: the size by the flags, which counts 16 bytes for the position.
		auto unsized = Plain(STATIC);
		unsized.buffers[0].descriptor &= ~0xFull;
		Check(render::VertexStride(unsized.buffers[0].descriptor) == 44 && Positions(render::Decode(unsized), { { 0, 0, 0 }, { 4, 0, 0 }, { 4, 4, 0 }, { 0, 4, 0 } }), "stride by the flags");

		// The colour's offset lies past the vertex: it is ignored, the rest is not.
		auto outside = Plain(STATIC);
		outside.buffers[0].descriptor |= 0xFull << 24;
		outside.material.flags = render::RawMaterial::kVertexColours;
		const auto kept = render::Decode(outside);
		Check(kept && kept->geometry.vertices[0].r == 1.0f && kept->geometry.vertices[0].a == 1.0f && kept->geometry.vertices[0].u == 0.25f, "an attribute past the stride is ignored");
		auto noSkin = Skinned(STATIC);
		noSkin.buffers[0].descriptor |= 0xFull << 28;
		Check(!render::Decode(noSkin), "a skin past the stride can't be posed");

		// Without stored normals they are made from the triangles, but the winding stays unjudged.
		auto       bare = Plain({ 20, { 0, 16 } });
		const auto made = render::Decode(bare);
		Check(made && !made->geometry.windingFront && made->geometry.vertices[0].nz > 0.99f, "missing normals are made");

		Check(!render::Decode(Plain(STATIC), { .look = render::Look::kItem })->geometry.windingFront, "an item is never culled by its winding");
		Check(render::Decode(Plain(STATIC), { .recomputeNormals = true })->geometry.windingFront, "recomputing keeps what the stored normals said");
		auto flipped = Plain(STATIC);
		for (std::size_t i = 0; i < 4; ++i) {
			flipped.buffers[0].bytes[i * 44 + 22] = 0;
		}
		Check(render::Decode(flipped)->geometry.vertices[0].nz < -0.99f, "stored normals stay");
		const auto fresh = render::Decode(flipped, { .recomputeNormals = true });
		Check(fresh->geometry.vertices[0].nz > 0.99f && !fresh->geometry.windingFront, "recomputed normals, winding judged by the stored ones");
	}

	void Space()
	{
		auto shape = Plain(STATIC);
		shape.world = { { 0, -1, 0, 1, 0, 0, 0, 0, 1 }, { 10, 20, 30 }, 2.0f };  // x to y
		shape.toModel = Move(-10, -20, -30);
		const auto result = render::Decode(shape);
		Check(Positions(result, { { 0, 0, 0 }, { 0, 8, 0 }, { -8, 8, 0 }, { -8, 0, 0 } }), "rotated, scaled, moved, into the model's space");
		Check(result && result->material.normalTurn == shape.world.rotate, "an unskinned normal map turns with the shape");
	}

	void Bones()
	{
		auto shape = Skinned(STATIC);
		Check(Positions(render::Decode(shape), { { 0, 0, 0 }, { 104, 0, 0 }, { 204, 4, 0 }, { 300, 4, 0 } }), "each vertex by its bone");

		shape.bones[1].skinToBone = Move(0, 0, 5);
		shape.toModel = Move(0, 1000, 0);
		const auto moved = render::Decode(shape);
		Check(moved && At(moved->geometry.vertices[1], { 104, 1000, 5 }), "toModel * world * skinToBone");

		// Weights that don't add up to one are divided by their sum.
		auto corners = SQUARE;
		for (auto& corner : corners) {
			corner.weights = { 0.25f, 0.25f, NOT_A_NUMBER, -1.0f };
			corner.bones = { 0, 2, 3, 3 };
		}
		shape = Skinned(STATIC);
		shape.buffers[0] = Pack(STATIC, corners);
		auto result = render::Decode(shape);
		Check(result && At(result->geometry.vertices[1], { 104, 0, 0 }) && !result->missingInfluences, "blended; NaN and negative weights ignored");

		// A missing bone: the others make up for it, and what is left alone goes where the shape is.
		shape.bones[2].world.reset();
		result = render::Decode(shape);
		Check(result && At(result->geometry.vertices[1], { 4, 0, 0 }) && result->missingInfluences == 4 && !result->unposedVertices, "an empty bone's weight goes to the others");
		shape.bones[0].world.reset();
		shape.world = Move(0, 0, 7);
		result = render::Decode(shape);
		Check(result && At(result->geometry.vertices[1], { 4, 0, 7 }) && result->unposedVertices == 4, "without any bone, the shape's own place");
		shape.bones.clear();
		result = render::Decode(shape);
		Check(result && At(result->geometry.vertices[1], { 4, 0, 7 }), "no skeleton at all");

		// The normal follows the heaviest bone, the normal map the one that leads most vertices.
		shape = Skinned(STATIC);
		const std::array<float, 9> turned{ 1, 0, 0, 0, 0, 1, 0, -1, 0 };  // z to y
		shape.bones[2].world->rotate = turned;
		corners = SQUARE;
		for (std::size_t i = 0; i < corners.size(); ++i) {
			corners[i].weights = { 0.25f, 0.75f };
			corners[i].bones = { 1, static_cast<std::uint8_t>(i ? 2 : 1) };
		}
		std::swap(corners[1].weights[0], corners[1].weights[1]);
		std::swap(corners[1].bones[0], corners[1].bones[1]);
		shape.buffers[0] = Pack(STATIC, corners);
		result = render::Decode(shape);
		Check(result && result->geometry.vertices[1].ny > 0.99f && result->geometry.vertices[0].nz > 0.99f, "normals turn with the heaviest bone");
		Check(result && result->material.normalTurn == turned, "the leading bone turns the normal map");
	}

	void Partitions()
	{
		// What FUCK gets wrong: two partitions share vertices 1 and 2, and each lists only some bones,
		// {5, 7, 9} and {7, 9, 200}. The bytes in the vertices count the skin's bones all the same.
		auto corners = SQUARE;
		for (auto& corner : corners) {
			corner.weights = { 1.0f };
		}
		corners[0].bones = { 5 };
		corners[1].bones = { 7 };
		corners[2].bones = { 9 };
		corners[3].bones = { 200 };
		auto shape = Skinned(STATIC, 201);
		shape.buffers[0] = Pack(STATIC, corners);
		shape.partitions = { Partition({ 0, 1, 2 }), Partition({ 2, 1, 3 }) };
		const std::vector<Point> expected{ { 500, 0, 0 }, { 704, 0, 0 }, { 904, 4, 0 }, { 20000, 4, 0 } };
		auto                     result = render::Decode(shape);
		Check(Positions(result, expected), "partitions share vertices, and the bytes count the skin's bones");
		Check(result && result->geometry.indices == std::vector<std::uint32_t>{ 0, 1, 2, 2, 1, 3 }, "indices of both partitions");

		// A copy of the array is the same array.
		shape.buffers.push_back(shape.buffers[0]);
		shape.partitions[1].buffer = 1;
		Check(Positions(render::Decode(shape), expected), "an equal second buffer is not posed again");
		corners[1].position[2] = 50.0f;
		shape.buffers[1] = Pack(STATIC, corners);
		result = render::Decode(shape);
		Check(result && result->geometry.vertices.size() == 6 && At(result->geometry.vertices[1], { 704, 0, 0 }) && At(result->geometry.vertices[4], { 704, 0, 50 }), "a different second buffer is posed on its own");

		// Hidden body parts are drawn unless asked otherwise.
		shape = Skinned(STATIC);
		shape.partitions = { Partition({ 0, 1, 2 }), Partition({ 0, 2, 3 }) };
		shape.partitions[0].visible = false;
		Check(render::Decode(shape)->geometry.indices.size() == 6, "hidden partitions are drawn by default");
		result = render::Decode(shape, { .hideInvisiblePartitions = true });
		Check(Positions(result, { { 0, 0, 0 }, { 204, 4, 0 }, { 300, 4, 0 } }), "hidden partitions left out");

		// One without vertices, as the capture leaves it: the others are drawn.
		shape.partitions[0].buffer = render::RawPartition::NO_BUFFER;
		result = render::Decode(shape);
		Check(result && result->geometry.indices.size() == 3, "a partition without vertices costs only itself");

		// Old data: indices into the partition's own list. Only where they can't be anything else.
		shape = Skinned(STATIC);
		shape.partitions = { Partition({ 0, 1, 2 }) };
		shape.partitions[0].vertexMap = { 1, 2, 3 };
		Check(Positions(render::Decode(shape), { { 104, 0, 0 }, { 204, 4, 0 }, { 300, 4, 0 } }), "indices into the vertex map");
		shape.partitions = { Partition({ 1, 2, 3 }) };
		shape.partitions[0].vertexMap = { 1, 2, 3 };
		Check(Positions(render::Decode(shape), { { 104, 0, 0 }, { 204, 4, 0 }, { 300, 4, 0 } }), "indices into the whole array");
		shape.partitions = { Partition({ 0, 1, 2 }) };
		shape.partitions[0].vertexMap = { 1, 0, 2 };
		Check(Positions(render::Decode(shape), { { 0, 0, 0 }, { 104, 0, 0 }, { 204, 4, 0 } }), "the whole array where both would do");
	}

	void Broken()
	{
		auto result = render::Decode(Plain(STATIC, SQUARE, { 0, 1, 2, 0, 2, 4 }));
		Check(result && result->droppedTriangles == 1 && result->geometry.indices.size() == 3 && result->geometry.vertices.size() == 3, "one bad index costs its triangle, not the shape");
		result = render::Decode(Plain(STATIC, SQUARE, { 9, 9, 9 }));
		Check(!result && result.error().text.contains("1 triangles"), "only bad indices");
		Check(!render::Decode(Plain(STATIC, SQUARE, {})), "no triangles");

		auto corners = SQUARE;
		corners.push_back({ { NOT_A_NUMBER, 0, 0 } });
		corners.push_back({ { 1e9f, 0, 0 } });
		result = render::Decode(Plain(STATIC, corners));
		Check(result && result->geometry.vertices.size() == 4 && result->geometry.max[0] == 4.0f, "garbage no triangle uses changes nothing");
		Check(!render::Decode(Plain(STATIC, corners, { 0, 1, 4 })), "a NaN position");
		Check(!render::Decode(Plain(STATIC, corners, { 0, 1, 5 })), "a position far out");

		auto shape = Plain(STATIC);
		shape.buffers[0].bytes.resize(44 * 3);
		result = render::Decode(shape);
		Check(result && result->droppedTriangles == 1, "fewer bytes than vertices");
		shape.material.kind = render::RawMaterial::Kind::kNone;
		Check(!render::Decode(shape), "no known shader");
	}

	void Sources()
	{
		auto target = Skinned(DYNAMIC);
		target.dynamic = true;
		target.name = "head";
		target.dynamicPositions = { { 0, 0, 0 }, { 1, 0, 0 }, { 1, 1, 0 }, { 0, 1, 0 } };
		for (auto& bone : target.bones) {
			bone.world = render::Transform{};
		}
		const std::vector<Point> own{ { 0, 0, 0 }, { 1, 0, 0 }, { 1, 1, 0 }, { 0, 1, 0 } };
		const std::vector<Point> theirs{ { 0, 0, 0 }, { 4, 0, 0 }, { 4, 4, 0 }, { 0, 4, 0 } };

		const auto with = [&](const auto& a_change) {
			auto shape = target;
			auto source = Skinned(STATIC);
			a_change(shape, source);
			shape.source = std::make_shared<const RawShape>(std::move(source));
			return render::Decode(shape);
		};
		const auto refused = [&](const auto& a_change) {
			const auto result = with(a_change);
			return Positions(result, own) && !result->usedSource;
		};
		auto result = with([](auto&, auto&) {});
		Check(Positions(result, theirs) && result->usedSource, "positions of a static source");
		result = with([](auto&, auto& a_source) {
			a_source.dynamic = true;
			a_source.dynamicPositions = { { 0, 0, 9 }, { 2, 0, 9 }, { 2, 2, 9 }, { 0, 2, 9 } };
		});
		Check(Positions(result, { { 0, 0, 9 }, { 2, 0, 9 }, { 2, 2, 9 }, { 0, 2, 9 } }), "positions of a dynamic source");
		// The target is 10 lower than the source at the reference bone.
		result = with([](auto& a_target, auto& a_source) {
			a_target.referenceBone = 1, a_source.referenceBone = 0;
			a_target.local = Move(0, 0, 3), a_target.rootParentToSkin = Move(0, 0, 4), a_target.bones[1].skinToBone = Move(0, 0, 3);
			a_source.bones[0].skinToBone = Move(0, 0, 20);
		});
		Check(result && result->usedSource && At(result->geometry.vertices[0], { 0, 0, 10 }), "compared at the reference bone");

		Check(refused([](auto&, auto& a_source) { a_source.dynamic = true; }), "a dynamic source without positions has no fallback");
		Check(refused([](auto&, auto& a_source) { a_source.partitions[0].indices[2] = 3; }), "different triangles");
		Check(refused([](auto&, auto& a_source) { a_source.partitions = { Partition({ 0, 1, 2 }), Partition({ 0, 2, 3 }) }; }), "different partitions");
		Check(refused([](auto& a_target, auto& a_source) {
				  a_target.partitions.push_back(Partition({}));
				  a_target.partitions[1].triangles = 1;
				  a_source.partitions = a_target.partitions;
			  }),
		      "a triangle list that is missing on both sides");
		Check(refused([](auto&, auto& a_source) { a_source.trishapeVertexCount = 5; }), "different vertex count");
		Check(refused([](auto&, auto& a_source) { a_source.skinned = false; }), "an unskinned source");
		Check(refused([](auto&, auto& a_source) { a_source.buffers[0].descriptor &= ~(1ull << 44); }), "a source without positions");
		Check(refused([](auto&, auto& a_source) { a_source.buffers[0].bytes.resize(100); }), "a source with too few bytes");
		Check(refused([](auto& a_target, auto&) { a_target.local.scale = 1e-7f; }), "a space of no size");
		Check(refused([](auto&, auto& a_source) { a_source.local.translate[0] = NOT_A_NUMBER; }), "positions that are not finite");
		Check(refused([](auto&, auto& a_source) { a_source.local.translate[0] = 2e6f; }), "positions too far out cost the source, not the shape");
		Check(refused([](auto& a_target, auto&) { a_target.name.clear(); }), "no name");

		// Only dynamic shapes are replaced.
		auto still = Skinned(STATIC);
		still.source = std::make_shared<const RawShape>(Skinned(STATIC));
		Check(!render::Decode(still)->usedSource, "a static target keeps its own");
	}

	// Decoded, uploaded and drawn: the square fills the middle of the picture in its texture's colour.
	void Drawn()
	{
		auto device = render::PrivateDevice::Create(true);
		Require(device.has_value(), "software device");
		auto* const d3d = device->device.Get();

		auto shape = Plain(STATIC, { { { -4, 0, -4 } }, { { 4, 0, -4 } }, { { 4, 0, 4 } }, { { -4, 0, 4 } } }, { 0, 2, 1, 0, 3, 2 });
		for (std::size_t i = 0; i < 4; ++i) {
			const std::array<std::uint8_t, 4> front{ 128, 255, 128, 0 };
			std::memcpy(shape.buffers[0].bytes.data() + i * 44 + 20, front.data(), 4);
		}
		shape.material.diffuse.view = scenes::Texture(d3d, [](int, int, int) { return scenes::Byte(200, 40, 20); });

		const auto decoded = render::Decode(shape);
		Require(decoded.has_value(), "decoded for drawing");
		Check(decoded->geometry.windingFront && !decoded->material.twoSided, "one-sided with a front");
		const auto mesh = render::Upload(d3d, *decoded);
		Require(mesh.has_value() && mesh->indexCount == 6 && mesh->diffuse, "uploaded");
		Check(!render::Upload(nullptr, *decoded), "no device");

		auto renderer = render::Renderer::Create(d3d);
		auto surface = render::Surface::Create(d3d, 32, 32);
		Require(renderer && surface, "renderer and surface");
		auto       readback = render::Readback::Create(*surface).value();
		const auto pixel = [&](float a_yaw) {
			const render::Camera camera{ .yaw = a_yaw };
			const std::span      meshes(&*mesh, 1);
			Check(renderer->Draw(device->context.Get(), { .meshes = meshes, .view = render::Frame(render::BoundsOf(meshes).value(), camera), .light = render::StudioLight(camera), .transparent = true }, *surface), "draw");
			(void)readback.Copy(device->context.Get(), *surface);
			render::Image image;
			Require(readback.Read(device->context.Get(), image) == render::Progress::kDone, "read");
			const auto* p = image.rgba.data() + (16 * 32 + 16) * 4;
			return scenes::Texel{ p[0], p[1], p[2], p[3] };
		};
		const auto front = pixel(0.0f);
		Check(front[3] == 255 && front[0] > 60 && front[0] > 2 * front[1], "the front is drawn in its texture's colour");
		Check(pixel(180.0f)[3] == 0, "the back is culled");
	}
}

int main()
{
	Layouts();
	Space();
	Bones();
	Partitions();
	Broken();
	Sources();
	Drawn();
	std::cout << (failures ? "decode tests failed\n" : "decode tests passed\n");
	return failures ? 1 : 0;
}
