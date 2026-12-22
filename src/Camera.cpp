#include "render/Camera.h"

#include <algorithm>
#include <cmath>

namespace render
{
	using namespace DirectX;

	namespace
	{
		constexpr float MIN_FACTOR = 1e-3f;

		XMVECTOR ToEye(const Camera& a_camera)
		{
			const float yaw = XMConvertToRadians(a_camera.yaw);
			const float pitch = XMConvertToRadians(std::clamp(a_camera.pitch, -89.0f, 89.0f));
			return XMVectorSet(std::sin(yaw) * std::cos(pitch), std::cos(yaw) * std::cos(pitch), std::sin(pitch), 0.0f);
		}
	}

	std::optional<Bounds> BoundsOf(std::span<const Mesh> a_meshes, bool a_faceOnly)
	{
		std::optional<Bounds> result;
		for (const auto& mesh : a_meshes) {
			if (!mesh.hasBounds || (a_faceOnly && !mesh.faceGen)) {
				continue;
			}
			const XMFLOAT3 low{ mesh.min.data() };
			const XMFLOAT3 high{ mesh.max.data() };
			if (!result) {
				result = Bounds{ low, high };
				continue;
			}
			XMStoreFloat3(&result->min, XMVectorMin(XMLoadFloat3(&result->min), XMLoadFloat3(&low)));
			XMStoreFloat3(&result->max, XMVectorMax(XMLoadFloat3(&result->max), XMLoadFloat3(&high)));
		}
		return result;
	}

	View Frame(const Bounds& a_bounds, const Camera& a_camera, float a_aspect)
	{
		const auto  low = XMLoadFloat3(&a_bounds.min);
		const auto  high = XMLoadFloat3(&a_bounds.max);
		const float radius = std::max(0.5f * XMVectorGetX(XMVector3Length(high - low)), 1.0f);
		const float margin = std::max(a_camera.margin, MIN_FACTOR);
		const float zoom = std::max(a_camera.zoom, MIN_FACTOR);
		const float aspect = std::max(a_aspect, MIN_FACTOR);
		// The shorter side fits the model, the longer one sees more.
		const float wide = std::max(aspect, 1.0f);
		const float tall = std::max(1.0f / aspect, 1.0f);

		const auto toEye = ToEye(a_camera);
		const auto right = XMVector3Normalize(XMVector3Cross(-toEye, XMVectorSet(0.0f, 0.0f, 1.0f, 0.0f)));
		const auto up = XMVector3Cross(right, -toEye);
		const auto at = (low + high) * 0.5f - right * (a_camera.pan.x * radius) - up * (a_camera.pan.y * radius);

		float    distance;
		XMMATRIX projection;
		if (a_camera.projection == Projection::kPerspective) {
			const float half = 0.5f * XMConvertToRadians(std::clamp(a_camera.fieldOfView, 1.0f, 120.0f));
			distance = radius * margin / std::sin(half);
			projection = XMMatrixPerspectiveFovRH(2.0f * std::atan(std::tan(half) * tall), aspect, std::max(distance - radius * 2.0f, distance * 0.01f), distance + radius * 2.0f);
		} else {
			distance = radius * 4.0f;
			const float size = radius * margin * 2.0f;
			projection = XMMatrixOrthographicRH(size * wide, size * tall, radius * 2.0f, radius * 6.0f);
		}
		projection = projection * XMMatrixScaling(zoom, zoom, 1.0f);

		const auto eye = XMVectorMultiplyAdd(toEye, XMVectorReplicate(distance), at);
		View       result;
		// Right-handed, as the game's world is, so the picture isn't mirrored
		XMStoreFloat4x4(&result.viewProj, XMMatrixLookAtRH(eye, at, XMVectorSet(0.0f, 0.0f, 1.0f, 0.0f)) * projection);
		XMStoreFloat3(&result.eye, eye);
		return result;
	}

	Light StudioLight(const Camera& a_camera)
	{
		const float yaw = XMConvertToRadians(a_camera.yaw);
		Light       result;
		XMStoreFloat3(&result.direction, XMVector3Normalize(ToEye(a_camera) + XMVectorSet(-0.45f * std::cos(yaw), 0.45f * std::sin(yaw), 0.6f, 0.0f)));
		return result;
	}

	Light PortraitLight(const Camera& a_camera)
	{
		auto result = StudioLight(a_camera);
		result.ambient = 0.48f;
		return result;
	}
}
