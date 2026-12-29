#pragma once
#include "render/Mesh.h"

#include <DirectXMath.h>

#include <cstdint>
#include <optional>
#include <span>

namespace render
{
	struct Bounds
	{
		DirectX::XMFLOAT3 min{};
		DirectX::XMFLOAT3 max{};
	};
	// Of all meshes that have bounds, or of the FaceGen ones only.
	[[nodiscard]] std::optional<Bounds> BoundsOf(std::span<const Mesh> a_meshes, bool a_faceOnly = false);

	enum class Projection : std::uint8_t
	{
		kPerspective,
		kOrthographic,
	};

	// An orbit around the middle of the framed bounds. The defaults frame as FUCK's portraits do.
	struct Camera
	{
		Projection        projection = Projection::kPerspective;
		float             yaw = 0.0f;           // degrees; 0 looks at the front (+Y)
		float             pitch = 0.0f;         // degrees; positive looks down, limited to +-89
		float             margin = 1.05f;       // space around the model; 1 is a tight fit
		float             zoom = 1.0f;          // enlarges the picture without moving the camera
		float             fieldOfView = 30.0f;  // degrees, the shorter side; perspective only
		DirectX::XMFLOAT2 pan{};                // moves the model right / up, in radii of the bounds
	};

	struct View
	{
		DirectX::XMFLOAT4X4 viewProj{};  // row vectors, right-handed
		DirectX::XMFLOAT3   eye{};
	};

	// FUCK's studio: a key light with fill, top and rim derived from it. The defaults are the even
	// light of its DrawMeshes(); its portraits are lit by PortraitLight().
	struct Light
	{
		DirectX::XMFLOAT3 direction{ 0.0f, 0.0f, 1.0f };  // towards the key light
		float             ambient = 0.36f;
		float             key = 0.56f;
		float             fill = 0.30f;
		float             top = 0.08f;
		float             rim = 0.12f;
		float             shadow = 0.0f;  // how much of the key light its shadow takes away, up to 1; needs meshes with bounds
	};

	// Fits the bounding sphere, so turning the model never changes its size.
	// a_aspect is width / height of the target.
	[[nodiscard]] View Frame(const Bounds& a_bounds, const Camera& a_camera, float a_aspect = 1.0f);
	// The key light up and to one side of the camera.
	[[nodiscard]] Light StudioLight(const Camera& a_camera);
	// The same with the softer shade of FUCK's portraits. Goes with PORTRAIT_GRADE.
	[[nodiscard]] Light PortraitLight(const Camera& a_camera);
}
