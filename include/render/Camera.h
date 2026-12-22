#pragma once
#include <DirectXMath.h>

#include <cstdint>

namespace render
{
	struct Bounds
	{
		DirectX::XMFLOAT3 min{};
		DirectX::XMFLOAT3 max{};
	};

	enum class Projection : std::uint8_t
	{
		kOrthographic,
		kPerspective,
	};

	// An orbit around the middle of the framed bounds.
	struct Camera
	{
		Projection        projection = Projection::kOrthographic;
		float             yaw = 0.f;     // degrees; 0 looks at the front (+Y)
		float             pitch = 0.f;   // degrees; positive looks down, limited to +-89
		float             zoom = 1.f;    // 1 fits the bounds
		float             margin = 1.05f;
		float             fieldOfView = 30.f;  // degrees, the shorter side; perspective only
		DirectX::XMFLOAT2 pan{};               // right / up, in radii of the bounds
	};

	struct View
	{
		DirectX::XMFLOAT4X4 view{};
		DirectX::XMFLOAT4X4 projection{};
		DirectX::XMFLOAT3   eye{};
	};

	// Fits the bounding sphere, so turning the model never changes its size.
	// a_aspect is width / height of the target.
	[[nodiscard]] View Frame(const Bounds& a_bounds, const Camera& a_camera, float a_aspect = 1.f);
}
