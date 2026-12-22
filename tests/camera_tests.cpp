#include "render/Camera.h"
#include "render/Material.h"
#include "render/Mesh.h"

#include <cmath>
#include <iostream>

namespace
{
	using namespace DirectX;

	int failures = 0;

	void Check(bool a_ok, const char* a_name)
	{
		if (!a_ok) {
			std::cerr << "FAILED: " << a_name << '\n';
			++failures;
		}
	}

	XMFLOAT3 Project(const render::View& a_view, FXMVECTOR a_point)
	{
		XMFLOAT3 out;
		XMStoreFloat3(&out, XMVector3TransformCoord(a_point, XMLoadFloat4x4(&a_view.view) * XMLoadFloat4x4(&a_view.projection)));
		return out;
	}
}

int main()
{
	const render::Bounds box{ { 10.f, -20.f, 0.f }, { 30.f, 40.f, 120.f } };
	const auto           centre = XMVectorSet(20.f, 10.f, 60.f, 0.f);

	for (const auto projection : { render::Projection::kOrthographic, render::Projection::kPerspective }) {
		for (const float aspect : { 1.f, 0.5f, 2.f }) {
			for (float yaw = 0.f; yaw < 360.f; yaw += 30.f) {
				for (const float pitch : { -90.f, -35.f, 0.f, 35.f, 90.f }) {
					const auto view = render::Frame(box, { .projection = projection, .yaw = yaw, .pitch = pitch }, aspect);
					const auto middle = Project(view, centre);
					Check(std::abs(middle.x) < 1e-3f && std::abs(middle.y) < 1e-3f, "the middle is centred");
					for (int i = 0; i < 8; ++i) {
						const auto p = Project(view, XMVectorSet(i & 1 ? 30.f : 10.f, i & 2 ? 40.f : -20.f, i & 4 ? 120.f : 0.f, 0.f));
						Check(std::abs(p.x) <= 1.f && std::abs(p.y) <= 1.f && p.z >= 0.f && p.z <= 1.f, "every corner is inside the picture");
					}
				}
			}
		}
		const auto front = render::Frame(box, { .projection = projection });
		Check(front.eye.y > 40.f, "yaw 0 looks from the front (+Y)");
		Check(Project(front, centre + XMVectorSet(5.f, 0.f, 0.f, 0.f)).x < 0.f, "seen from the front, +X is on the left (not mirrored)");
		Check(Project(front, centre + XMVectorSet(0.f, 0.f, 5.f, 0.f)).y > 0.f, "+Z is up");
		Check(render::Frame(box, { .projection = projection, .pitch = 30.f }).eye.z > 60.f, "positive pitch looks down");
		const auto panned = Project(render::Frame(box, { .projection = projection, .pan = { 0.2f, 0.1f } }), centre);
		Check(panned.x > 0.f && panned.y > 0.f, "pan moves the model right and up");
		const auto point = centre + XMVectorSet(0.f, 0.f, 10.f, 0.f);
		const auto zoomed = Project(render::Frame(box, { .projection = projection, .zoom = 2.f }), point);
		Check(std::abs(zoomed.y - 2.f * Project(front, point).y) < 1e-3f, "zoom 2 doubles the size");
		const auto empty = render::Frame({}, { .projection = projection });
		Check(std::isfinite(empty.projection._11) && std::isfinite(empty.eye.y), "empty bounds stay finite");
	}
	if (!failures) {
		std::cout << "camera cases passed\n";
	}
	return failures != 0;
}
