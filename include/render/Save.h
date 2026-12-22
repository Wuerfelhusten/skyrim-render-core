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
	// Creates folders and writes straight into the target, which nobody else can open meanwhile. No
	// renaming: MO2's virtual file system has crashed in it. So a crash can leave half a file: a
	// cache must check what it loads. A target in use is an error and keeps its content.
	[[nodiscard]] std::expected<void, std::string> WriteFile(const std::filesystem::path& a_path, const std::vector<std::byte>& a_bytes);
}
