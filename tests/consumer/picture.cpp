#include "examples.h"

render::Image Picture(const render::PrivateDevice& a_gpu, std::span<const render::Mesh> a_meshes)
{
	auto* const device = a_gpu.device.Get();
	auto* const context = a_gpu.context.Get();
	const auto  renderer = render::Renderer::Create(device).value();
	auto        surface = render::Surface::Create(device, 256, 256).value();
	auto        readback = render::Readback::Create(surface).value();

	const render::Camera camera{ .yaw = 25.0f, .pitch = 10.0f };
	const render::Scene  scene{
		 .meshes = a_meshes,
		 .view = render::Frame(render::BoundsOf(a_meshes).value(), camera),
		 .light = render::StudioLight(camera),
		 .transparent = true,
	};
	render::Image image;
	if (renderer.Draw(context, scene, surface) && readback.Copy(context, surface)) {
		(void)readback.Read(context, image);  // waits for the GPU: only on a private device
	}
	return image;
}
