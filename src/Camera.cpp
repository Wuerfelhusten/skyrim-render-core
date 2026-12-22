#include "render/Camera.h"

#include <algorithm>
#include <cmath>

namespace render
{
	using namespace DirectX;

	View Frame(const Bounds& a_bounds, const Camera& a_camera, float a_aspect)
	{
		constexpr float MIN_RADIUS = 1e-3f;
		constexpr float MIN_FACTOR = 1e-3f;

		const auto  low = XMLoadFloat3(&a_bounds.min);
		const auto  high = XMLoadFloat3(&a_bounds.max);
		const float radius = std::max(XMVectorGetX(XMVector3Length(high - low)) * 0.5f, MIN_RADIUS);

		const float yaw = XMConvertToRadians(a_camera.yaw);
		const float pitch = XMConvertToRadians(std::clamp(a_camera.pitch, -89.f, 89.f));
		const auto  toEye = XMVectorSet(std::sin(yaw) * std::cos(pitch), std::cos(yaw) * std::cos(pitch), std::sin(pitch), 0.f);
		const auto  right = XMVector3Normalize(XMVector3Cross(-toEye, XMVectorSet(0.f, 0.f, 1.f, 0.f)));
		const auto  up = XMVector3Cross(right, -toEye);
		// Panning moves the camera, so the model goes the other way on screen: negated.
		const auto centre = (low + high) * 0.5f - right * (a_camera.pan.x * radius) - up * (a_camera.pan.y * radius);

		const float aspect = std::max(a_aspect, MIN_FACTOR);
		const float scale = std::max(a_camera.margin, MIN_FACTOR) / std::max(a_camera.zoom, MIN_FACTOR);
		// Half extents of the shorter side; the longer side sees more.
		const float wide = std::max(aspect, 1.f);
		const float tall = std::max(1.f / aspect, 1.f);
		// The sphere, wherever panning put it, stays between the depth planes.
		const float depth = radius * 1.01f;

		float    distance = radius * 2.f;
		XMMATRIX projection;
		if (a_camera.projection == Projection::kOrthographic) {
			const float size = radius * scale * 2.f;
			projection = XMMatrixOrthographicRH(size * wide, size * tall, distance - depth, distance + depth);
		} else {
			const float half = XMConvertToRadians(std::clamp(a_camera.fieldOfView, 1.f, 120.f)) * 0.5f;
			distance = radius / std::sin(half);
			const float nearZ = std::max(distance - depth, radius * 0.01f);
			const float size = std::tan(half) * scale * nearZ * 2.f;
			projection = XMMatrixPerspectiveRH(size * wide, size * tall, nearZ, distance + depth);
		}

		const auto eye = centre + toEye * distance;
		View       result;
		XMStoreFloat4x4(&result.view, XMMatrixLookToRH(eye, -toEye, up));
		XMStoreFloat4x4(&result.projection, projection);
		XMStoreFloat3(&result.eye, eye);
		return result;
	}
}
