// What the software renderer can't show: rows with padding, and what is left of a failed read.
#include "Rig.h"
#include "Scenes.h"

#include <cstdlib>
#include <new>

namespace
{
	bool outOfMemory = false;
}

void* operator new(std::size_t a_size)
{
	// Only pictures are that large here.
	void* const memory = outOfMemory && a_size > 100000 ? nullptr : std::malloc(a_size ? a_size : 1);
	if (!memory) {
		throw std::bad_alloc();
	}
	return memory;
}
void operator delete(void* a_memory) noexcept { std::free(a_memory); }
void operator delete(void* a_memory, std::size_t) noexcept { std::free(a_memory); }

namespace
{
	void TestRowPadding(const Rig& a_hardware, const Rig& a_software)
	{
		const auto ball = scenes::Upload(a_hardware.d3d, scenes::Ball(10)), softBall = scenes::Upload(a_software.d3d, scenes::Ball(10));
		// Four bytes a pixel, so neither fills a row of whole 256 bytes.
		for (const std::uint32_t width : { 61u, 100u }) {
			const auto  aspect = static_cast<float>(width) / 64.0f;
			const auto  actual = a_hardware.Shot(Front({ &ball, 1 }, aspect), width, 64), expected = a_software.Shot(Front({ &softBall, 1 }, aspect), width, 64);
			std::size_t different = 0;
			for (std::size_t i = kAlpha; i < expected.rgba.size(); i += 4) {
				different += (actual.rgba[i] != 0) != (expected.rgba[i] != 0);
			}
			Check(different < 40 && Covered(expected) > 500, std::format("hardware and software cover the same but for the edge at width {}: {} differ", width, different));
		}
	}

	void TestReadAfterFailure(const Rig& a_rig)
	{
		const auto ball = scenes::Upload(a_rig.d3d, scenes::Ball(10));
		auto       surface = render::Surface::Create(a_rig.d3d, 512, 512, 1).value();
		auto       readback = render::Readback::Create(surface).value();
		Require(a_rig.renderer->Draw(a_rig.context, Front({}), surface) && readback.Copy(a_rig.context, surface), "empty draw");
		render::Image image;
		bool          thrown = false;
		outOfMemory = true;
		try {
			(void)readback.Read(a_rig.context, image);
		} catch (const std::bad_alloc&) {
			thrown = true;
		}
		outOfMemory = false;
		Check(thrown, "no memory for the picture");
		Require(a_rig.renderer->Draw(a_rig.context, Front({ &ball, 1 }), surface) && readback.Copy(a_rig.context, surface), "draw");
		Check(Centre(a_rig.Read(readback), kAlpha) == 255, "the next picture is the new one");
	}
}

int main()
{
	auto device = render::PrivateDevice::Create();
	Require(device.has_value(), "device");
	if (device->software) {
		return Skip("no GPU");
	}
	const Rig hardware(std::move(*device));
	TestRowPadding(hardware, Rig::Software());
	TestReadAfterFailure(hardware);
	return Finish("hardware");
}
