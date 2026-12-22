// The same scenes through FUCK's own drawing code and through this library.
#include "Scenes.h"

#include "render/Async.h"
#include "render/Device.h"

#include <d3dcompiler.h>

#include <algorithm>
#include <cstring>
#include <memory>
#include <ranges>
#include <unordered_map>
#include <wrl/client.h>

namespace reference
{
	using Microsoft::WRL::ComPtr;

	namespace logger
	{
		void error(const char* a_format, auto&&...) { std::cerr << "reference: " << a_format << '\n'; }
	}

	struct Request
	{
		bool  frameFace = false;
		float margin = 1.05f;
		float yaw = 0.0f;
		float pitch = 0.0f;
	};

#pragma warning(push, 0)
#include "reference/FuckDraw.inl"
#pragma warning(pop)

	Mesh Convert(const render::Mesh& a_in)
	{
		Mesh out;
#define COPY(a_field) out.a_field = a_in.a_field
#define SHARE(a_field) out.a_field = a_in.a_field.Get()
		SHARE(vertexBuffer), SHARE(indexBuffer), SHARE(diffuse), SHARE(faceTint), SHARE(detail), SHARE(normalMap), SHARE(glow), SHARE(envMap), SHARE(envMask), SHARE(palette);
		COPY(tangentNormals), COPY(uvTransform), COPY(envUntinted), COPY(envMaskInAlpha), COPY(envScale), COPY(normalTurn), COPY(faceGen), COPY(plain), COPY(specularStrength), COPY(specularPower);
		COPY(emissive), COPY(emissiveStrength), COPY(indexCount), COPY(tint), COPY(hasTint), COPY(useAlpha), COPY(blendAlpha), COPY(split), COPY(alpha), COPY(cutoff), COPY(min), COPY(max), COPY(hasBounds);
		COPY(twoSided), COPY(vertexAlpha), COPY(effect), COPY(windingFront), COPY(effectColour), COPY(effectScale), COPY(paletteAlpha), COPY(falloff), COPY(falloffData), COPY(additive), COPY(skinTint), COPY(skinTintColour);
#undef COPY
#undef SHARE
		return out;
	}
}

int main()
{
	auto device = render::PrivateDevice::Create(true);
	Require(device.has_value(), "software device");
	auto* const d3d = device->device.Get();
	auto* const context = device->context.Get();
	auto        renderer = render::Renderer::Create(d3d);
	Require(renderer.has_value(), renderer ? "" : renderer.error());

	constexpr std::uint32_t SIZE = 128;
	int                     worst = 0;
	std::size_t             compared = 0, different = 0;
	for (const auto& scene : scenes::All(d3d)) {
		std::vector<reference::Mesh> meshes;
		std::ranges::transform(scene.meshes, std::back_inserter(meshes), reference::Convert);
		for (const auto& [yaw, pitch] : { std::pair{ 0.0f, 0.0f }, std::pair{ 35.0f, 20.0f }, std::pair{ 200.0f, -30.0f } }) {
			for (const std::uint32_t supersample : { 1u, 2u, 4u }) {
				for (const bool transparent : { false, true }) {
					reference::Params params{};
					reference::Frame(meshes, { .yaw = yaw, .pitch = pitch }, params);
					params.exposure = 1.2f;
					params.saturation = 1.1f;
					params.contrast = 1.05f;
					params.backdropLift = 0.02f;
					std::vector<std::uint8_t> expected(SIZE * SIZE * 4);
					Require(reference::Draw(d3d, context, meshes, params, SIZE, supersample, transparent, expected.data()), "reference draw");

					const render::Camera camera{ .yaw = yaw, .pitch = pitch };
					const auto           bounds = render::BoundsOf(scene.meshes);
					Require(bounds.has_value(), "scene bounds");
					auto surface = render::Surface::Create(d3d, SIZE, SIZE, supersample);
					Require(surface.has_value(), "surface");
					Require(renderer->Draw(context, { .meshes = scene.meshes, .view = render::Frame(*bounds, camera), .light = render::StudioLight(camera), .grade = { 1.2f, 1.1f, 1.05f }, .transparent = transparent, .backdropLift = 0.02f }, *surface), "draw");
					auto readback = render::Readback::Create(*surface);
					Require(readback.has_value(), "readback");
					readback->Copy(context, *surface);
					render::Image actual;
					Require(readback->Read(context, actual) == render::Progress::kDone, "read");

					int         largest = 0;
					std::size_t drawn = 0;
					for (std::size_t i = 0; i < expected.size(); ++i) {
						const int difference = std::abs(int(expected[i]) - int(actual.rgba[i]));
						largest = std::max(largest, difference);
						different += difference != 0;
						drawn += i % 4 == 3 && expected[i];
					}
					compared += expected.size();
					worst = std::max(worst, largest);
					Check(largest <= 1, scene.name + ": differs from FUCK by " + std::to_string(largest) + "/255 (yaw " + std::to_string(int(yaw)) + ", " + std::to_string(supersample) + "x" + (transparent ? ", transparent)" : ")"));
					Check(drawn > 1000, scene.name + ": the picture is not empty");
				}
			}
		}
	}
	std::cout << "largest difference " << worst << "/255, " << different << " of " << compared << " values\n";
	return failures != 0;
}
