#include "Check.h"

#include "render/Device.h"
#include "render/Save.h"

#include <DirectXTex.h>

#include <format>
#include <thread>

namespace
{
	const std::uint8_t* Data(const std::vector<std::byte>& a_file) { return reinterpret_cast<const std::uint8_t*>(a_file.data()); }

	render::Image Picture()
	{
		render::Image image{ 64, 32, {} };
		for (int y = 0; y < 32; ++y) {
			for (int x = 0; x < 64; ++x) {
				image.rgba.insert(image.rgba.end(), { static_cast<std::uint8_t>(x * 4), static_cast<std::uint8_t>(y * 8), 128, static_cast<std::uint8_t>(x < 32 ? 255 : 100) });
			}
		}
		return image;
	}

	// Has to run before anything else encodes: whichever thread does so first sets up COM for the
	// whole process, and only if that thread is gone by the next picture can it have been set up wrongly.
	void TestShortLivedThreads(const render::Image& a_image)
	{
		for (int i = 0; i < 3; ++i) {
			std::jthread([&] { Check(render::EncodePNG(a_image).has_value(), "PNG on a plain thread"); }).join();
		}
	}

	void TestPNG(const render::Image& a_image)
	{
		const auto png = render::EncodePNG(a_image);
		Require(png.has_value(), png ? "" : png.error());
		DirectX::ScratchImage loaded;
		Require(SUCCEEDED(DirectX::LoadFromWICMemory(Data(*png), png->size(), DirectX::WIC_FLAGS_IGNORE_SRGB | DirectX::WIC_FLAGS_FORCE_RGB, nullptr, loaded)), "PNG loads");
		const auto& metadata = loaded.GetMetadata();
		Check(metadata.format == DXGI_FORMAT_R8G8B8A8_UNORM && metadata.width == a_image.width && metadata.height == a_image.height && std::equal(a_image.rgba.begin(), a_image.rgba.end(), loaded.GetPixels()),
		      "PNG keeps every pixel and its alpha");
		Check(std::string_view(reinterpret_cast<const char*>(png->data()), png->size()).contains("sRGB"), "PNG is tagged sRGB");
		Check(!render::EncodePNG({}) && !render::EncodePNG({ 4, 4, std::vector<std::uint8_t>(60) }), "PNG of an empty or short image is refused");
	}

	void TestBC7(const render::Image& a_image)
	{
		// The software renderer runs the same compute shaders as a GPU.
		const auto device = render::PrivateDevice::Create(true).value();
		const auto fast = render::EncodeBC7(a_image, device.device.Get()), slow = render::EncodeBC7(a_image);
		Require(fast && slow, "BC7");
		for (const auto* dds : { &*fast, &*slow }) {
			Check(dds->size() == 148 + 64 * 32, "BC7 file size");
			DirectX::ScratchImage packed, unpacked;
			Require(SUCCEEDED(DirectX::LoadFromDDSMemory(Data(*dds), dds->size(), DirectX::DDS_FLAGS_NONE, nullptr, packed)) &&
			            SUCCEEDED(DirectX::Decompress(*packed.GetImages(), DXGI_FORMAT_R8G8B8A8_UNORM, unpacked)),
			        "BC7 loads");
			int worst = 0;
			for (std::size_t i = 0; i < a_image.rgba.size(); ++i) {
				worst = std::max(worst, std::abs(int(unpacked.GetPixels()[i]) - int(a_image.rgba[i])));
			}
			Check(worst < 12, "BC7 stays close to the picture");
		}
		Check(*fast != *slow, "the device does the work if there is one: its encoder gives other bytes than the CPU's");
		Check(!render::EncodeBC7({ 5, 4, std::vector<std::uint8_t>(80) }) && !render::EncodeBC7({ 4, 5, std::vector<std::uint8_t>(80) }), "BC7 needs multiples of 4");
		Check(!render::EncodeBC7({ 4, 4, std::vector<std::uint8_t>(60) }), "BC7 of a short image is refused");
	}

	void TestWriteFile()
	{
		const std::vector longer(5000, std::byte{ 1 }), shorter(100, std::byte{ 2 });
		// By process, as several of these may run at once.
		const auto      folder = std::filesystem::temp_directory_path() / std::format("render-core-test-{}", GetCurrentProcessId());
		const auto      path = folder / L"\u00e4\u00f6 \u65e5" / "picture.png";
		std::error_code error;
		const auto      alone = [&] { return std::distance(std::filesystem::directory_iterator(path.parent_path(), error), {}) == 1; };
		Check(render::WriteFile(path, longer).has_value() && std::filesystem::file_size(path, error) == longer.size(), "write, in a new folder");
		Check(render::WriteFile(path, shorter).has_value() && std::filesystem::file_size(path, error) == shorter.size() && alone(), "replace, with nothing left beside it");

		const auto reader = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
		Require(reader != INVALID_HANDLE_VALUE, "reader");
		Check(!render::WriteFile(path, longer), "a file in use is an error");
		std::vector<std::byte> content(longer.size());
		DWORD                  read = 0;
		Check(ReadFile(reader, content.data(), static_cast<DWORD>(content.size()), &read, nullptr) && read == shorter.size() && content[0] == shorter[0] && alone(), "and keeps its content");
		CloseHandle(reader);

		Check(!render::WriteFile(path.parent_path(), shorter) && std::filesystem::is_directory(path.parent_path(), error), "a folder is not a file");
		Check(render::WriteFile(path, {}).has_value() && std::filesystem::file_size(path, error) == 0 && !error, "an empty file");
		std::filesystem::remove_all(folder, error);
	}
}

int main()
{
	const auto image = Picture();
	TestShortLivedThreads(image);
	TestPNG(image);
	TestBC7(image);
	TestWriteFile();
	return Finish("save");
}
