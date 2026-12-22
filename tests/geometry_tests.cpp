// Shapes made ready for the GPU, against fixed cases and FUCK's own code.
#include "Reference.h"
#include "Rig.h"
#include "Scenes.h"

#include <limits>

namespace
{
	using Indices = std::vector<std::uint32_t>;

	render::Vertex At(float a_x, float a_y, float a_z, float a_nz = 0.0f) { return { a_x, a_y, a_z, 0.0f, 0.0f, 0.0f, 0.0f, a_nz }; }

	bool Near(float a_a, float a_b) { return std::abs(a_a - a_b) < 1e-3f; }

	bool Faces(const render::Vertex& a_vertex, float a_x, float a_y, float a_z) { return Near(a_vertex.nx, a_x) && Near(a_vertex.ny, a_y) && Near(a_vertex.nz, a_z); }

	// Turns over the first of every a_every triangles.
	scenes::Shape Reversed(scenes::Shape a_shape, std::size_t a_every)
	{
		for (std::size_t i = 0; i < a_shape.indices.size(); i += 3 * a_every) {
			std::swap(a_shape.indices[i], a_shape.indices[i + 1]);
		}
		return a_shape;
	}

	void TestNormals()
	{
		std::vector single{ At(0, 0, 0), At(1, 0, 0), At(0, 1, 0) };
		render::FillMissingNormals(single, { 0, 1, 2, 0, 1, 90000000 });
		Check(Faces(single[0], 0, 0, 1), "a normal by the winding, and a bad index is skipped");

		// Two triangles at a right angle, meeting in vertices that are not quite the same.
		std::vector seam{ At(0, 0, 0), At(1, 0, 0), At(0, 1, 0), At(0.0002f, 0, 0), At(0, 1, 0), At(0, 0, 1) };
		render::FillMissingNormals(seam, { 0, 1, 2, 3, 4, 5 });
		const float half = std::sqrt(0.5f);
		Check(Faces(seam[0], half, 0, half) && Faces(seam[3], half, 0, half) && Faces(seam[2], half, 0, half), "copies at a seam share a normal");
		Check(Faces(seam[1], 0, 0, 1) && Faces(seam[5], 1, 0, 0), "the others keep their triangle's");

		// A card's two faces at one place, and a vertex there without a normal.
		std::vector card{ At(0, 0, 0, 1), At(1, 0, 0, 1), At(0, 1, 0, 1), At(0, 0, 0, -1), At(0, 1, 0, -1), At(1, 0, 0, -1), At(0, 0, 0) };
		render::FillMissingNormals(card, { 0, 1, 2, 3, 4, 5 });
		Check(Faces(card[6], 0, 0, 1) && Faces(card[3], 0, 0, -1), "a card's two faces are not mixed");
	}

	void TestWinding()
	{
		const auto ball = scenes::Ball(5);
		Check(render::WindingMatchesNormals(ball.vertices, ball.indices), "winding and normals agree");
		const auto fifth = Reversed(ball, 5), all = Reversed(ball, 1);
		Check(!render::WindingMatchesNormals(fifth.vertices, fifth.indices), "four of five are not enough");
		Check(!render::WindingMatchesNormals(all.vertices, all.indices), "winding against the normals");
	}

	void TestAgainstReference()
	{
		const auto half = [] {
			auto shape = scenes::Ball(7);
			for (std::size_t i = 0; i < shape.vertices.size(); i += 2) {
				shape.vertices[i].nx = shape.vertices[i].ny = shape.vertices[i].nz = 0.0f;
			}
			return shape;
		}();
		static_assert(sizeof(reference::Vertex) == sizeof(render::Vertex));
		for (const auto& shape : { scenes::Ball(7), scenes::Ball(7, { 100, -30, 5 }, false), half, Reversed(scenes::Ball(7), 1), Reversed(scenes::Ball(7), 12), Reversed(half, 5) }) {
			auto                           ours = shape.vertices;
			std::vector<reference::Vertex> theirs(ours.size());
			std::memcpy(theirs.data(), ours.data(), ours.size() * sizeof(render::Vertex));
			Check(render::WindingMatchesNormals(ours, shape.indices) == reference::WindingMatchesNormals(theirs, shape.indices), "winding as FUCK judges it");
			render::FillMissingNormals(ours, shape.indices);
			reference::FillMissingNormals(theirs, shape.indices);
			Check(!std::memcmp(ours.data(), theirs.data(), ours.size() * sizeof(render::Vertex)), "normals as FUCK fills them");
		}
	}

	void TestBuild()
	{
		const std::vector corner{ At(1, -5, 9), At(2, 7, 11), At(3, 0, 10) };
		const auto        built = render::Geometry::Build(corner, { 0, 1, 2 });
		Require(built.has_value(), "a triangle");
		Check(built->min == std::array{ 1.0f, -5.0f, 9.0f } && built->max == std::array{ 3.0f, 7.0f, 11.0f }, "bounds");
		Check(!built->windingFront && !Faces(built->vertices[0], 0, 0, 0), "normals are filled, but the winding is not trusted for them");
		auto ball = scenes::Ball(5);
		Check(render::Geometry::Build(ball.vertices, ball.indices).value().windingFront, "the winding is trusted if stored normals agree");

		Check(!render::Geometry::Build(corner, { 0, 1, 3 }), "an index past the end is refused");
		Check(!render::Geometry::Build(corner, {}) && !render::Geometry::Build({}, {}) && !render::Geometry::Build({}, { 0, 0, 0 }), "empty shapes are refused");
		Check(!render::Geometry::Build(corner, { 0, 1 }) && !render::Geometry::Build(corner, { 0, 1, 2, 0 }), "half a triangle is refused");

		// Any of them would spoil the bounds, and so the framing of every other shape.
		for (const std::size_t vertex : { 0u, 1u, 2u }) {
			for (const float bad : { std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), -1.1e6f, 1.1e6f }) {
				for (const auto axis : { &render::Vertex::px, &render::Vertex::py, &render::Vertex::pz }) {
					auto broken = corner;
					broken[vertex].*axis = bad;
					Check(!render::Geometry::Build(broken, { 0, 1, 2 }), "a position that is not finite or too far out is refused");
				}
			}
		}
	}

	void TestUpload()
	{
		const auto   device = render::PrivateDevice::Create(true).value();
		auto* const  d3d = device.device.Get();
		const auto   geometry = render::Geometry::Build({ At(0, 0, 0), At(1, 0, 0), At(0, 1, 0) }, { 0, 1, 2 }).value();
		render::Mesh mesh;
		mesh.plain = mesh.windingFront = true;
		Check(!render::Upload(d3d, render::Geometry{}, mesh) && !render::Upload(nullptr, geometry, mesh), "nothing to upload, or nowhere");
		Check(mesh.plain && !mesh.vertexBuffer && !mesh.hasBounds, "a failure changes nothing");
		Check(render::Upload(d3d, geometry, mesh) && mesh.vertexBuffer && mesh.indexBuffer && mesh.indexCount == 3, "upload");
		Check(!mesh.plain && !mesh.windingFront && mesh.hasBounds && mesh.max == geometry.max, "the mesh describes the new shape");
	}
}

int main()
{
	TestNormals();
	TestWinding();
	TestAgainstReference();
	TestBuild();
	TestUpload();
	return Finish("geometry");
}
