#pragma once
#include "render/Ref.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

struct ID3D11Buffer;
struct ID3D11Device;
struct ID3D11ShaderResourceView;

namespace render
{
	// Posed and in the model's own space: right-handed, +Y is the front, +Z is up.
	struct Vertex
	{
		float px, py, pz;
		float u, v;
		float nx, ny, nz;
		float r = 1.0f, g = 1.0f, b = 1.0f, a = 1.0f;  // the vertex colour, which hair takes its tint by
	};
	static_assert(sizeof(Vertex) == 48 && offsetof(Vertex, u) == 12 && offsetof(Vertex, nx) == 20 && offsetof(Vertex, r) == 32);

	// How a shape looks. Field names and defaults are those of FUCK's renderer. Views belong to
	// the device the mesh is drawn on.
	struct Material
	{
		Ref<ID3D11ShaderResourceView> diffuse;                                // none draws grey
		Ref<ID3D11ShaderResourceView> faceTint;                               // FaceGen's tint texture, laid over the face's own
		Ref<ID3D11ShaderResourceView> detail;                                 // FaceGen's detail texture, which the tinted face is scaled by
		Ref<ID3D11ShaderResourceView> normalMap;                              // model space, turned into the model's by normalTurn, or
		bool                          tangentNormals = false;                 // tangent space; its alpha is where it shines
		std::array<float, 4>          uvTransform{ 0.0f, 0.0f, 1.0f, 1.0f };  // offset, then scale
		std::array<float, 9>          normalTurn{ 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f };
		float                         specularStrength = 0.10f;
		float                         specularPower = 42.0f;
		Ref<ID3D11ShaderResourceView> glow;  // where it glows, lit by its emissive colour
		std::array<float, 3>          emissive{};
		float                         emissiveStrength = 0.0f;
		Ref<ID3D11ShaderResourceView> envMap;                  // a cube map it reflects, as metal does; a plain studio if it is only a placeholder
		Ref<ID3D11ShaderResourceView> envMask;                 // where it reflects, else everywhere; a complex material's is told apart when drawn
		bool                          envMaskInAlpha = false;  // in its alpha, e.g. a normal map's gloss, rather than its red
		bool                          envUntinted = false;     // reflects as glass, e.g. an eye's cornea
		float                         envScale = 0.0f;
		Ref<ID3D11ShaderResourceView> surface;                 // True PBR's roughness, metal, occlusion and reflectance, else where skin shines
		bool                          truePbr = false;
		float                         roughnessScale = 1.0f;   // of True PBR, as is
		float                         specularLevel = 0.04f;
		bool                          faceGen = false;  // part of the face, for framing it alone
		bool                          hasTint = false;  // hair
		std::array<float, 3>          tint{ 1.0f, 1.0f, 1.0f };
		bool                          skinTint = false;  // skin, its tone soft-lit over its diffuse
		std::array<float, 3>          skinTintColour{ 1.0f, 1.0f, 1.0f };

		bool  useAlpha = false;     // the diffuse's alpha cuts or fades it
		bool  blendAlpha = false;   // blended over what is behind it
		bool  additive = false;     // added instead; needs blendAlpha
		bool  split = false;        // blended but cut too, so drawn solid where strong and blended where faint
		bool  vertexAlpha = false;  // its vertex colours' alpha fades it too
		float alpha = 1.0f;
		float cutoff = 0.0f;    // alpha at or below isn't drawn
		bool  twoSided = true;  // drawn from behind too, else only its side facing the camera

		bool                          effect = false;  // drawn unlit, as an effect shader's glowing shell
		std::array<float, 4>          effectColour{ 1.0f, 1.0f, 1.0f, 1.0f };
		float                         effectScale = 1.0f;
		Ref<ID3D11ShaderResourceView> palette;  // what the diffuse's green picks its colour from
		bool                          paletteAlpha = false;
		bool                          falloff = false;
		std::array<float, 4>          falloffData{ 1.0f, 0.0f, 1.0f, 1.0f };  // the two cosines, then the opacity at each
	};

	struct Mesh : Material
	{
		Ref<ID3D11Buffer>    vertexBuffer;  // Vertex
		Ref<ID3D11Buffer>    indexBuffer;   // 32-bit triangle list
		std::uint32_t        indexCount = 0;
		bool                 plain = false;         // a caller's own vertices: the first 32 bytes of Vertex, without the colour
		bool                 windingFront = false;  // its winding agrees with its normals, so a one-sided one is culled by it
		bool                 hasBounds = false;
		std::array<float, 3> min{};
		std::array<float, 3> max{};
	};

	// Smooth normals from the triangles, for vertices whose stored normal is zero.
	void FillMissingNormals(std::vector<Vertex>& a_vertices, const std::vector<std::uint32_t>& a_indices);
	// Whether the stored normals face the way the triangles are wound, nearly everywhere.
	[[nodiscard]] bool WindingMatchesNormals(const std::vector<Vertex>& a_vertices, const std::vector<std::uint32_t>& a_indices);
	// A shape ready for the GPU: checked, with normals, winding and bounds. Needs no device, so
	// it can be built and tested anywhere.
	struct Geometry
	{
		static constexpr float MAX_COORDINATE = 1e6f;

		// Judges the winding by the stored normals before it fills the missing ones. Empty if there
		// is no triangle, an index is past the vertices, or a position is not finite or too far out:
		// skip that shape, as one such vertex would spoil the framing of all of them.
		[[nodiscard]] static std::optional<Geometry> Build(std::vector<Vertex> a_vertices, std::vector<std::uint32_t> a_indices);

		// members
		std::vector<Vertex>        vertices;
		std::vector<std::uint32_t> indices;
		bool                       windingFront = false;
		std::array<float, 3>       min{};
		std::array<float, 3>       max{};
	};

	// Creates the buffers and sets everything in a_out but its material. Any thread, as a device
	// is free-threaded. a_out is unchanged on failure.
	[[nodiscard]] bool Upload(ID3D11Device* a_device, const Geometry& a_geometry, Mesh& a_out);
}
