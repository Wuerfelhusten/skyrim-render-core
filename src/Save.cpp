#include "render/Save.h"

#include "D3D.h"

#include <DirectXTex.h>
#include <objbase.h>

#include <limits>

namespace render
{
	namespace
	{
		[[nodiscard]] bool Valid(const Image& a_image)
		{
			return a_image.width && a_image.height && a_image.rgba.size() == static_cast<std::size_t>(a_image.width) * a_image.height * 4;
		}

		[[nodiscard]] DirectX::Image Wrap(const Image& a_image)
		{
			return { a_image.width, a_image.height, DXGI_FORMAT_R8G8B8A8_UNORM, static_cast<std::size_t>(a_image.width) * 4, a_image.rgba.size(), const_cast<std::uint8_t*>(a_image.rgba.data()) };
		}

		[[nodiscard]] std::vector<std::byte> Bytes(const DirectX::Blob& a_blob)
		{
			const auto* first = reinterpret_cast<const std::byte*>(a_blob.GetConstBufferPointer());
			return { first, first + a_blob.GetBufferSize() };
		}

		// DirectXTex keeps its WIC factory for the life of the process, so COM must live as long:
		// ending it after a picture left the factory dangling and the next one crashed. This keeps
		// the multithreaded apartment up without changing any thread's own mode.
		[[nodiscard]] HRESULT KeepCOM()
		{
			static const HRESULT result = [] {
				CO_MTA_USAGE_COOKIE cookie;
				return CoIncrementMTAUsage(&cookie);
			}();
			return result;
		}
	}

	std::expected<std::vector<std::byte>, std::string> EncodePNG(const Image& a_image)
	{
		if (!Valid(a_image)) {
			return std::unexpected("PNG: empty image");
		}
		DirectX::Blob blob;
		detail::Steps step;
		if (step(KeepCOM(), "COM").Failed()) {
			return std::unexpected(step.error);
		}
		if (step(DirectX::SaveToWICMemory(Wrap(a_image), DirectX::WIC_FLAGS_FORCE_SRGB, DirectX::GetWICCodec(DirectX::WIC_CODEC_PNG), blob), "PNG").Failed()) {
			return std::unexpected(step.error);
		}
		return Bytes(blob);
	}

	std::expected<std::vector<std::byte>, std::string> EncodeBC7(const Image& a_image, ID3D11Device* a_device)
	{
		if (!Valid(a_image) || a_image.width % 4 || a_image.height % 4) {
			return std::unexpected("BC7: the size must be a multiple of 4");
		}
		const auto            source = Wrap(a_image);
		DirectX::ScratchImage compressed;
		HRESULT               result = E_FAIL;
		if (a_device) {
			result = DirectX::Compress(a_device, source, DXGI_FORMAT_BC7_UNORM, DirectX::TEX_COMPRESS_DEFAULT, DirectX::TEX_ALPHA_WEIGHT_DEFAULT, compressed);
		}
		if (FAILED(result)) {
			result = DirectX::Compress(source, DXGI_FORMAT_BC7_UNORM, DirectX::TEX_COMPRESS_BC7_QUICK | DirectX::TEX_COMPRESS_PARALLEL, DirectX::TEX_THRESHOLD_DEFAULT, compressed);
		}
		DirectX::Blob blob;
		detail::Steps step;
		if (!step(result, "BC7").Failed()) {
			step(DirectX::SaveToDDSMemory(compressed.GetImages(), compressed.GetImageCount(), compressed.GetMetadata(), DirectX::DDS_FLAGS_NONE, blob), "BC7 file");
		}
		if (step.Failed()) {
			return std::unexpected(step.error);
		}
		return Bytes(blob);
	}

	std::expected<void, std::string> WriteFile(const std::filesystem::path& a_path, const std::vector<std::byte>& a_bytes)
	{
		if (a_bytes.size() > std::numeric_limits<DWORD>::max()) {
			return std::unexpected("File: too large");
		}
		if (a_path.has_parent_path()) {
			std::error_code ignored;  // opening the file reports it
			std::filesystem::create_directories(a_path.parent_path(), ignored);
		}
		const auto file = CreateFileW(a_path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (file == INVALID_HANDLE_VALUE) {
			return std::unexpected(std::format("File: could not open (error {})", GetLastError()));
		}
		DWORD      written = 0;
		const bool complete = ::WriteFile(file, a_bytes.data(), static_cast<DWORD>(a_bytes.size()), &written, nullptr) && written == a_bytes.size() && FlushFileBuffers(file);
		const auto code = GetLastError();
		if (!CloseHandle(file) || !complete) {
			DeleteFileW(a_path.c_str());
			return std::unexpected(std::format("File: could not write (error {})", code));
		}
		return {};
	}
}
