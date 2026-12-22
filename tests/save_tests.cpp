#include "Check.h"

#include "render/Device.h"
#include "render/Save.h"

#include <DirectXTex.h>

#include <thread>

int main()
{
	render::Image image{ 64, 32, {} };
	for (int y = 0; y < 32; ++y) {
		for (int x = 0; x < 64; ++x) {
			image.rgba.insert(image.rgba.end(), { static_cast<std::uint8_t>(x * 4), static_cast<std::uint8_t>(y * 8), 128, static_cast<std::uint8_t>(x < 32 ? 255 : 100) });
		}
	}
	const auto png = render::EncodePNG(image);
	Require(png.has_value(), png ? "" : png.error());
	DirectX::ScratchImage loaded;
	Require(SUCCEEDED(DirectX::LoadFromWICMemory(reinterpret_cast<const std::uint8_t*>(png->data()), png->size(), DirectX::WIC_FLAGS_IGNORE_SRGB | DirectX::WIC_FLAGS_FORCE_RGB, nullptr, loaded)), "PNG loads");
	bool        same = loaded.GetMetadata().format == DXGI_FORMAT_R8G8B8A8_UNORM && loaded.GetMetadata().width == 64;
	const auto* pixels = loaded.GetPixels();
	for (std::size_t i = 0; same && i < image.rgba.size(); ++i) {
		same = pixels[i] == image.rgba[i];
	}
	Check(same, "PNG keeps every pixel and its alpha");

	auto device = render::PrivateDevice::Create();
	Require(device.has_value(), "device");
	for (auto* d3d : { device->device.Get(), static_cast<ID3D11Device*>(nullptr) }) {
		const auto dds = render::EncodeBC7(image, d3d);
		Require(dds.has_value(), dds ? "" : dds.error());
		Check(dds->size() == 148 + 64 * 32, "BC7 file size");
		DirectX::ScratchImage packed, unpacked;
		Require(SUCCEEDED(DirectX::LoadFromDDSMemory(reinterpret_cast<const std::uint8_t*>(dds->data()), dds->size(), DirectX::DDS_FLAGS_NONE, nullptr, packed)) &&
		            SUCCEEDED(DirectX::Decompress(*packed.GetImages(), DXGI_FORMAT_R8G8B8A8_UNORM, unpacked)),
		        "BC7 loads");
		int worst = 0;
		for (std::size_t i = 0; i < image.rgba.size(); ++i) {
			worst = std::max(worst, std::abs(int(unpacked.GetPixels()[i]) - int(image.rgba[i])));
		}
		Check(worst < 12, "BC7 stays close to the picture");
	}
	Check(!render::EncodeBC7({ 5, 4, std::vector<std::uint8_t>(80) }), "BC7 needs multiples of 4");
	Check(!render::EncodePNG({}), "empty image is refused");

	// Encoding works on threads that never set up COM, one after another.
	for (int i = 0; i < 3; ++i) {
		std::jthread([&] { Check(render::EncodePNG(image).has_value(), "PNG on a plain thread"); }).join();
	}

	const auto folder = std::filesystem::temp_directory_path() / "render-core-test";
	const auto path = folder / L"\u00e4\u00f6 \u65e5" / "picture.png";
	Check(render::WriteFile(path, *png).has_value() && render::WriteFile(path, *png).has_value(), "write and replace, in a new folder");
	Check(std::filesystem::file_size(path) == png->size() && std::distance(std::filesystem::directory_iterator(path.parent_path()), {}) == 1, "whole file, nothing left beside it");
	std::filesystem::remove_all(folder);
	if (!failures) {
		std::cout << "save cases passed\n";
	}
	return failures != 0;
}
