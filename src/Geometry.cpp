#include "render/Mesh.h"

#include <DirectXMath.h>
#include <d3d11.h>

#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace render
{
	namespace detail
	{
		void AddRef(void* a_object) noexcept { static_cast<IUnknown*>(a_object)->AddRef(); }
		void Release(void* a_object) noexcept { static_cast<IUnknown*>(a_object)->Release(); }
	}

	// Smooth normals made from the vertices as posed, for vertices that came with none. A head with a model space normal map can
	// store none at all, and its fallback normal was then normalize(0), a NaN the shader drew black. Turned by the shape's winding,
	// the side the game draws. Copies of a vertex at one place are shared, as skin partitions and UV seams split them, unless their
	// stored normals disagree, as a card's two faces at one place do. A shape's stored normals are left as they are, as hair's are
	// shaped by hand
	void FillMissingNormals(std::vector<Vertex>& a_vertices, const std::vector<std::uint32_t>& a_indices)
	{
		const auto missing = [](const Vertex& a_v) { return a_v.nx == 0.0f && a_v.ny == 0.0f && a_v.nz == 0.0f; };
		if (std::ranges::none_of(a_vertices, missing)) {
			return;
		}

		// One slot a place, by its position to a thousandth of a unit, split where stored normals face apart
		struct Slot
		{
			float         nx, ny, nz;
			std::uint32_t next;  // the next slot at the same place, or ~0u
		};
		std::vector<Slot>                                slots;
		std::unordered_map<std::uint64_t, std::uint32_t> firstAt;
		std::vector<std::uint32_t>                       slotOf(a_vertices.size());
		slots.reserve(a_vertices.size());
		firstAt.reserve(a_vertices.size());
		const auto key = [](const Vertex& a_v) {
			const auto q = [](float f) { return static_cast<std::uint64_t>(static_cast<std::int64_t>(std::llround(f * 1000.0f)) & 0x1FFFFF); };
			return q(a_v.px) | (q(a_v.py) << 21) | (q(a_v.pz) << 42);
		};
		for (std::size_t i = 0; i < a_vertices.size(); ++i) {
			const auto& v = a_vertices[i];
			const auto  fresh = static_cast<std::uint32_t>(slots.size());
			auto [it, added] = firstAt.try_emplace(key(v), fresh);
			std::uint32_t at = it->second;
			if (!added) {
				// Joined to the first slot here whose stored normal agrees, a vertex without one joining the first
				std::uint32_t prev = ~0u;
				for (; at != ~0u; prev = at, at = slots[at].next) {
					const auto& s = slots[at];
					if (missing(v) || (s.nx == 0.0f && s.ny == 0.0f && s.nz == 0.0f) || v.nx * s.nx + v.ny * s.ny + v.nz * s.nz > 0.5f) {
						break;
					}
				}
				if (at == ~0u) {
					slots[prev].next = fresh;
					at = fresh;
				}
			}
			if (at == fresh) {
				slots.push_back({ v.nx, v.ny, v.nz, ~0u });
			}
			slotOf[i] = at;
		}

		// Each triangle's normal by its winding, its length twice its area, so bigger triangles count for more
		std::vector<DirectX::XMFLOAT3> sums(slots.size(), DirectX::XMFLOAT3{ 0.0f, 0.0f, 0.0f });
		for (std::size_t t = 0; t + 2 < a_indices.size(); t += 3) {
			const auto ia = a_indices[t], ib = a_indices[t + 1], ic = a_indices[t + 2];
			if (ia >= a_vertices.size() || ib >= a_vertices.size() || ic >= a_vertices.size()) {
				continue;
			}
			const auto& a = a_vertices[ia];
			const auto& b = a_vertices[ib];
			const auto& c = a_vertices[ic];
			const float ex = b.px - a.px, ey = b.py - a.py, ez = b.pz - a.pz;
			const float fx = c.px - a.px, fy = c.py - a.py, fz = c.pz - a.pz;
			const float nx = ey * fz - ez * fy, ny = ez * fx - ex * fz, nz = ex * fy - ey * fx;
			for (const auto i : { ia, ib, ic }) {
				auto& sum = sums[slotOf[i]];
				sum.x += nx, sum.y += ny, sum.z += nz;
			}
		}
		for (std::size_t i = 0; i < a_vertices.size(); ++i) {
			auto& v = a_vertices[i];
			if (!missing(v)) {
				continue;
			}
			const auto& sum = sums[slotOf[i]];
			const float len = std::sqrt(sum.x * sum.x + sum.y * sum.y + sum.z * sum.z);
			// Left at zero where its triangles cancel out or have no area, which the shader then takes from the surface
			if (len > 1e-12f) {
				v.nx = sum.x / len, v.ny = sum.y / len, v.nz = sum.z / len;
			}
		}
	}

	// Whether a shape's stored normals face the way its triangles are wound, nearly everywhere, so its winding can be trusted to
	// say which side is its front, as the game takes it. Not for a shape that stores none, or whose export disagrees with itself
	bool WindingMatchesNormals(const std::vector<Vertex>& a_vertices, const std::vector<std::uint32_t>& a_indices)
	{
		std::size_t judged = 0, agree = 0;
		for (std::size_t t = 0; t + 2 < a_indices.size(); t += 3) {
			const auto ia = a_indices[t], ib = a_indices[t + 1], ic = a_indices[t + 2];
			if (ia >= a_vertices.size() || ib >= a_vertices.size() || ic >= a_vertices.size()) {
				continue;
			}
			const auto& a = a_vertices[ia];
			const auto& b = a_vertices[ib];
			const auto& c = a_vertices[ic];
			const float ex = b.px - a.px, ey = b.py - a.py, ez = b.pz - a.pz;
			const float fx = c.px - a.px, fy = c.py - a.py, fz = c.pz - a.pz;
			const float d = (ey * fz - ez * fy) * (a.nx + b.nx + c.nx) + (ez * fx - ex * fz) * (a.ny + b.ny + c.ny) +
			                (ex * fy - ey * fx) * (a.nz + b.nz + c.nz);
			if (d == 0.0f) {
				continue;
			}
			++judged;
			agree += d > 0.0f;
		}
		return judged > 0 && agree * 10 >= judged * 9;
	}

	std::optional<Geometry> Geometry::Build(std::vector<Vertex> a_vertices, std::vector<std::uint32_t> a_indices)
	{
		if (a_vertices.empty() || a_indices.size() < 3 || a_indices.size() % 3 || std::ranges::max(a_indices) >= a_vertices.size()) {
			return std::nullopt;
		}
		Geometry result;
		result.min = result.max = { a_vertices[0].px, a_vertices[0].py, a_vertices[0].pz };
		for (const auto& v : a_vertices) {
			const float position[]{ v.px, v.py, v.pz };
			for (int i = 0; i < 3; ++i) {
				// Written so that NaN fails.
				if (!(std::abs(position[i]) <= MAX_COORDINATE)) {
					return std::nullopt;
				}
				result.min[i] = std::min(result.min[i], position[i]);
				result.max[i] = std::max(result.max[i], position[i]);
			}
		}
		result.windingFront = WindingMatchesNormals(a_vertices, a_indices);
		FillMissingNormals(a_vertices, a_indices);
		result.vertices = std::move(a_vertices);
		result.indices = std::move(a_indices);
		return result;
	}

	bool Upload(ID3D11Device* a_device, const Geometry& a_geometry, Mesh& a_out)
	{
		if (!a_device || a_geometry.vertices.empty() || a_geometry.indices.empty()) {
			return false;
		}
		Ref<ID3D11Buffer>      vertices;
		Ref<ID3D11Buffer>      indices;
		D3D11_BUFFER_DESC      desc{ static_cast<UINT>(a_geometry.vertices.size() * sizeof(Vertex)), D3D11_USAGE_IMMUTABLE, D3D11_BIND_VERTEX_BUFFER };
		D3D11_SUBRESOURCE_DATA data{ a_geometry.vertices.data() };
		if (FAILED(a_device->CreateBuffer(&desc, &data, vertices.Put()))) {
			return false;
		}
		desc = { static_cast<UINT>(a_geometry.indices.size() * sizeof(std::uint32_t)), D3D11_USAGE_IMMUTABLE, D3D11_BIND_INDEX_BUFFER };
		data = { a_geometry.indices.data() };
		if (FAILED(a_device->CreateBuffer(&desc, &data, indices.Put()))) {
			return false;
		}
		a_out.vertexBuffer = std::move(vertices);
		a_out.indexBuffer = std::move(indices);
		a_out.indexCount = static_cast<std::uint32_t>(a_geometry.indices.size());
		a_out.plain = false;
		a_out.windingFront = a_geometry.windingFront;
		a_out.min = a_geometry.min;
		a_out.max = a_geometry.max;
		a_out.hasBounds = true;
		return true;
	}
}
