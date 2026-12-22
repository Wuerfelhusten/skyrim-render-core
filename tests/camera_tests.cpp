#include "Check.h"

#include "render/Camera.h"

#include <cmath>
#include <cstring>
#include <vector>

namespace
{
	using namespace DirectX;

	constexpr auto PROJECTIONS = { render::Projection::kOrthographic, render::Projection::kPerspective };

	XMFLOAT3 Project(const render::View& a_view, FXMVECTOR a_point)
	{
		XMFLOAT3 out;
		XMStoreFloat3(&out, XMVector3TransformCoord(a_point, XMLoadFloat4x4(&a_view.viewProj)));
		return out;
	}

	bool Near(float a_a, float a_b) { return std::abs(a_a - a_b) < 2e-3f; }

	void TestFraming()
	{
		const render::Bounds box{ { 10.f, -20.f, 0.f }, { 30.f, 40.f, 120.f } };
		const auto           centre = XMVectorSet(20.f, 10.f, 60.f, 0.f);
		for (const auto projection : PROJECTIONS) {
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
			const auto point = centre + XMVectorSet(-7.f, 0.f, 10.f, 0.f);
			const auto plain = Project(front, point);
			const auto zoomed = Project(render::Frame(box, { .projection = projection, .zoom = 2.f }), point);
			Check(std::abs(zoomed.x - 2.f * plain.x) < 1e-3f && std::abs(zoomed.y - 2.f * plain.y) < 1e-3f, "zoom 2 doubles the size");
			const auto empty = render::Frame({}, { .projection = projection });
			Check(std::isfinite(empty.viewProj._11) && std::isfinite(empty.eye.y), "empty bounds stay finite");
		}
	}

	void TestTightFit()
	{
		constexpr render::Bounds BOX{ { -10.f, -10.f, -10.f }, { 10.f, 10.f, 10.f } };
		const float              radius = std::sqrt(300.f);
		for (const auto projection : PROJECTIONS) {
			for (const float fieldOfView : { 30.f, 60.f, 110.f }) {
				for (const float aspect : { 0.5f, 1.f, 2.f }) {
					const auto view = render::Frame(BOX, { .projection = projection, .margin = 1.f, .fieldOfView = fieldOfView }, aspect);
					// Where the outermost sight lines touch the bounding sphere: nearer than its middle in perspective.
					const float turn = projection == render::Projection::kPerspective ? XMConvertToRadians(fieldOfView) * 0.5f : 0.f;
					const float across = radius * std::cos(turn), towards = radius * std::sin(turn);
					Check(Near(Project(view, XMVectorSet(-across, towards, 0.f, 0.f)).x, std::min(1.f, 1.f / aspect)) &&
					          Near(Project(view, XMVectorSet(0.f, towards, across, 0.f)).y, std::min(1.f, aspect)),
					      "margin 1: the sphere touches the shorter side and no more");
					// At a wide angle the camera is so close that a near plane by the radius alone would be behind it.
					const float nearest = Project(view, XMVectorSet(0.f, radius, 0.f, 0.f)).z;
					Check(nearest >= 0.f && nearest <= 1.f, "the nearest point is not clipped");
				}
			}
		}
		const auto panned = render::Frame(BOX, { .projection = render::Projection::kOrthographic, .margin = 2.f, .zoom = 3.f, .pan = { 0.2f, 0.1f } });
		const auto middle = Project(panned, XMVectorZero());
		Check(Near(middle.x, 0.2f * 3.f / 2.f) && Near(middle.y, 0.1f * 3.f / 2.f), "pan is in radii");
		const auto beyond = render::Frame(BOX, { .pitch = 120.f }), limit = render::Frame(BOX, { .pitch = 89.f });
		Check(!std::memcmp(&beyond, &limit, sizeof(limit)), "pitch is limited to 89 degrees");
	}

	void TestBounds()
	{
		render::Mesh body, face, unknown;
		body.hasBounds = face.hasBounds = face.faceGen = true;
		body.min = { -1.f, -1.f, -1.f }, body.max = { 1.f, 1.f, 1.f };
		face.min = { 2.f, 2.f, 2.f }, face.max = { 3.f, 3.f, 3.f };
		unknown.min = { -99.f, -99.f, -99.f }, unknown.max = { 99.f, 99.f, 99.f };
		const std::vector meshes{ body, face, unknown };
		const auto        whole = render::BoundsOf(meshes);
		Check(whole && whole->min.x == -1.f && whole->min.z == -1.f && whole->max.x == 3.f && whole->max.z == 3.f, "bounds of all that have some");
		const auto part = render::BoundsOf(meshes, true);
		Check(part && part->min.x == 2.f && part->max.x == 3.f, "bounds of the face");
		Check(!render::BoundsOf(std::span(&unknown, 1)), "no bounds without any");
	}

	void TestLights()
	{
		const render::Camera camera{ .yaw = 40.f, .pitch = 10.f };
		const auto           studio = render::StudioLight(camera), portrait = render::PortraitLight(camera);
		Check(portrait.ambient == 0.48f && portrait.key == studio.key && portrait.fill == studio.fill && !std::memcmp(&portrait.direction, &studio.direction, sizeof(studio.direction)),
		      "a portrait differs from the studio only in its ambient light");
	}
}

int main()
{
	TestFraming();
	TestTightFit();
	TestBounds();
	TestLights();
	return Finish("camera");
}
