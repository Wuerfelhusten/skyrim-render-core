#pragma once
#include "render/Mesh.h"
#include "render/Shape.h"

#include <cstdint>
#include <expected>
#include <optional>
#include <string>

namespace render
{
	enum class Look : std::uint8_t
	{
		// FUCK's RenderModel(). Its light has ambient 0.48, its grade exposure 1.2 and saturation 1.1.
		kPortrait,
		// FUCK's DrawMeshes() with ReadMeshMaterial(): shine and self light from the material, and a
		// one-sided shape is never culled by its winding.
		kItem,
	};

	struct DecodeOptions
	{
		Look look = Look::kPortrait;
		bool recomputeNormals = false;         // for morphed shapes, whose stored normals are stale
		bool skinCountsAsFace = false;         // skin below the face node has faceGen set too, which changes a face-only framing
		bool hideInvisiblePartitions = false;  // leaves out body parts the game hides
	};

	struct Decoded
	{
		Geometry geometry;
		Material material;

		bool          usedSource = false;       // drawn with the geometry source's positions
		bool          texturesPending = false;  // a texture has a path but no view: not loaded yet, so capture again later, or missing for good, so not forever
		std::uint32_t droppedTriangles = 0;     // with an index past the vertices
		std::uint32_t missingInfluences = 0;    // vertex weights on a bone that is missing, which the others make up for
		std::uint32_t unposedVertices = 0;      // left without any bone, so placed by the shape's own transform
	};

	struct DecodeError
	{
		std::string text;
		bool        texturesPending = false;  // see-through and its texture has a path but no view, so another capture may do better
	};

	// Any thread. On an error the shape can't be drawn; skip it and keep the others.
	[[nodiscard]] std::expected<Decoded, DecodeError> Decode(const RawShape& a_shape, const DecodeOptions& a_options = {});
	// The look alone, without what depends on the pose (normalTurn). Empty for an unknown shader.
	[[nodiscard]] std::optional<Material> DecodeMaterial(const RawMaterial& a_material, Look a_look);
	// Creates the buffers. Empty if the device refuses. Its textures must be on that device, which isn't
	// checked: where a plugin wraps the game's device, even the game's own can name another.
	[[nodiscard]] std::optional<Mesh> Upload(ID3D11Device* a_device, const Decoded& a_shape);

	// Bytes per vertex of a BSGraphics::VertexDesc.
	[[nodiscard]] std::uint32_t VertexStride(std::uint64_t a_descriptor);
}
