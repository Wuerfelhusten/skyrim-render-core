// The same scenes through FUCK's own drawing code and through this library.
#include "Reference.h"
#include "Rig.h"
#include "Scenes.h"

namespace
{
	constexpr std::uint32_t SIZE = 128;

	struct Look
	{
		float         ambient = 0.5f;  // not the default, or a dropped one would not show
		render::Grade grade{ 1.2f, 1.1f, 1.05f };
		float         backdropLift = 0.02f;
	};

	class Parity
	{
	public:
		explicit Parity(const Rig& a_rig) :
			rig(a_rig) {}

		void Compare(const scenes::Scene& a_scene, const render::Camera& a_camera, std::uint32_t a_supersample, bool a_transparent, const Look& a_look = {})
		{
			std::vector<reference::Mesh> meshes;
			std::ranges::transform(a_scene.meshes, std::back_inserter(meshes), reference::Convert);
			reference::Params params{};
			reference::Frame(meshes, { .margin = a_camera.margin, .yaw = a_camera.yaw, .pitch = a_camera.pitch }, params);
			params.ambient = a_look.ambient;
			params.exposure = a_look.grade.exposure;
			params.saturation = a_look.grade.saturation;
			params.contrast = a_look.grade.contrast;
			params.backdropLift = a_look.backdropLift;
			std::vector<std::uint8_t> expected(SIZE * SIZE * 4);
			Require(reference::Draw(rig.d3d, rig.context, meshes, params, SIZE, a_supersample, a_transparent, expected.data()), "reference draw");

			// A caller that leaves some meshes without bounds frames the rest, as FUCK does.
			const auto bounds = render::BoundsOf(a_scene.meshes);
			Require(bounds.has_value(), "scene bounds");
			auto light = render::StudioLight(a_camera);
			light.ambient = a_look.ambient;
			const auto actual = rig.Shot({ .meshes = a_scene.meshes, .view = render::Frame(*bounds, a_camera), .light = light, .grade = a_look.grade, .transparent = a_transparent, .backdropLift = a_look.backdropLift }, SIZE, SIZE, a_supersample);

			int         largest = 0, largestAlpha = 0;
			std::size_t drawn = 0;
			for (std::size_t i = 0; i < expected.size(); ++i) {
				const int  difference = std::abs(int(expected[i]) - int(actual.rgba[i]));
				const bool alpha = i % 4 == kAlpha;
				largest = std::max(largest, difference);
				largestAlpha = std::max(largestAlpha, alpha ? difference : 0);
				different += difference != 0;
				drawn += alpha && expected[i];
			}
			compared += expected.size();
			worst = std::max(worst, largest);
			const auto name = std::format("{} (yaw {}, margin {}, {}x{})", a_scene.name, a_camera.yaw, a_camera.margin, a_supersample, a_transparent ? ", transparent" : "");
			Check(largest <= 1, std::format("{}: differs from FUCK by {}/255", name, largest));
			// The average of 4 or 16 samples can lie right between two values, where FUCK rounds up and
			// the GPU may not. That of 1 or 9 can't, so there a difference is wrong rounding.
			Check(largestAlpha == 0 || a_supersample == 2 || a_supersample == 4, std::format("{}: alpha is not rounded as FUCK's", name));
			Check(drawn > (a_camera.margin > 2.0f ? 100u : 1000u), std::format("{}: the picture is not empty, {} drawn", name, drawn));
		}

		// members
		const Rig&  rig;
		int         worst = 0;
		std::size_t compared = 0;
		std::size_t different = 0;
	};
}

int main()
{
	auto debug = Rig::Debug();
	auto rig = debug ? std::move(*debug) : Rig::Software();
	std::cout << (debug ? "with" : "without") << " the debug layer\n";

	Parity parity(rig);
	for (const auto& scene : scenes::All(rig.d3d)) {
		for (const auto& [yaw, pitch] : { std::pair{ 0.0f, 0.0f }, std::pair{ 35.0f, 20.0f }, std::pair{ 200.0f, -30.0f } }) {
			for (const bool transparent : { false, true }) {
				for (const std::uint32_t supersample : { 1u, 2u, 3u, 4u }) {
					parity.Compare(scene, { .yaw = yaw, .pitch = pitch }, supersample, transparent);
				}
				for (const float margin : { 0.6f, 2.5f }) {
					parity.Compare(scene, { .yaw = yaw, .pitch = pitch, .margin = margin }, 1, transparent);
				}
			}
		}
		// The look of FUCK's own portraits, by the values in its OnFrame().
		const render::Camera camera{ .yaw = 20.0f };
		const auto           ambient = render::PortraitLight(camera).ambient;
		Check(ambient == 0.48f && render::PORTRAIT_GRADE.exposure == 1.2f && render::PORTRAIT_GRADE.saturation == 1.1f && render::PORTRAIT_GRADE.contrast == 1.0f, "FUCK's portrait look");
		parity.Compare(scene, camera, 2, true, { ambient, render::PORTRAIT_GRADE, 0.0f });
	}
	rig.CheckMessages();
	std::cout << "largest difference " << parity.worst << "/255, " << parity.different << " of " << parity.compared << " values\n";
	return Finish("parity");
}
