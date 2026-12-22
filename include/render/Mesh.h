#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

// No Windows header in the public headers: CommonLib refuses to be included after one.
struct ID3D11Buffer;

namespace render
{
	// The one vertex layout of every renderer. Positions are posed and in model space:
	// right-handed, +Y is the front, +Z is up.
	struct Vertex
	{
		std::array<float, 3> position{};
		std::array<float, 2> uv{};
		std::array<float, 3> normal{};
		std::array<float, 4> colour{ 1.f, 1.f, 1.f, 1.f };
	};
	static_assert(sizeof(Vertex) == 48 && offsetof(Vertex, uv) == 12 && offsetof(Vertex, normal) == 20 && offsetof(Vertex, colour) == 32);

	enum class IndexFormat : std::uint8_t
	{
		kUInt16,
		kUInt32,
	};

	// Buffers belong to the caller and to the device the mesh is drawn on.
	struct Mesh
	{
		ID3D11Buffer* vertices = nullptr;  // Vertex
		ID3D11Buffer* indices = nullptr;   // triangle list
		IndexFormat   indexFormat = IndexFormat::kUInt16;
		std::uint32_t indexCount = 0;
	};
}
