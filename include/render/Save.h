#pragma once
#include "render/Async.h"

#include <cstddef>
#include <expected>
#include <filesystem>
#include <string>
#include <vector>

// Target render::images (vcpkg feature "images").
namespace render
{
	[[nodiscard]] std::expected<std::vector<std::byte>, std::string> EncodePNG(const Image& a_image);
	// A BC7 .dds without mips, which Skyrim and its Scaleform load. Compressed on a_device's
	// immediate context, so give a private device or none (then on the CPU, far slower), never
	// the game's. Width and height must be multiples of 4.
	[[nodiscard]] std::expected<std::vector<std::byte>, std::string> EncodeBC7(const Image& a_image, ID3D11Device* a_device = nullptr);
	// Creates folders, writes beside the target and then replaces it, so no reader sees half a file.
	[[nodiscard]] std::expected<void, std::string> WriteFile(const std::filesystem::path& a_path, const std::vector<std::byte>& a_bytes);
}
