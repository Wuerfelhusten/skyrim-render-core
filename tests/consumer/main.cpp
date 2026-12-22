#include "examples.h"

#include <array>
#include <fstream>
#include <iostream>
#include <string_view>

namespace
{
	int failures = 0;

	void Check(bool a_ok, std::string_view a_name)
	{
		if (!a_ok) {
			std::cerr << "FAILED: " << a_name << '\n';
			++failures;
		}
	}

	bool StartsWith(const std::filesystem::path& a_file, std::string_view a_magic)
	{
		std::array<char, 4> start{};
		std::ifstream(a_file, std::ios::binary).read(start.data(), start.size());
		return std::string_view(start.data(), start.size()) == a_magic;
	}
}

int main()
try {
	// The software renderer, so it also runs without a graphics card.
	const auto gpu = render::PrivateDevice::Create(true).value();

	// A triangle facing the camera, without normals.
	const auto   geometry = render::Geometry::Build({ { -1, 0, -1 }, { 1, 0, -1 }, { 0, 0, 1 } }, { 0, 1, 2 }).value();
	render::Mesh mesh;
	Check(render::Upload(gpu.device.Get(), geometry, mesh), "upload");

	const auto image = Picture(gpu, { &mesh, 1 });
	if (image.width != 256 || image.height != 256 || image.rgba.size() != 256 * 256 * 4) {
		std::cerr << "FAILED: no picture\n";
		return 1;
	}
	const auto* const middle = &image.rgba[(128 * 256 + 128) * 4];
	Check(middle[3] == 255 && middle[0] > 0, "the triangle covers the middle");
	Check(image.rgba[3] == 0, "the corner stays clear");

#ifdef WITH_IMAGES
	const auto folder = std::filesystem::current_path();
	Save(image, folder);
	Check(StartsWith(folder / "model.png", "\x89PNG"), "PNG file");
	Check(StartsWith(folder / "model.dds", "DDS "), "DDS file");
#endif
	std::cout << (failures ? "failed\n" : "passed\n");
	return failures ? 1 : 0;
} catch (const std::exception& error) {
	std::cerr << "FAILED: " << error.what() << '\n';
	return 1;
}
