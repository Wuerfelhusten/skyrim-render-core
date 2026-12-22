#pragma once
#include "render/Renderer.h"

#include <d3d11.h>

#include <expected>
#include <format>
#include <string>
#include <wrl/client.h>

namespace render::detail
{
	using Microsoft::WRL::ComPtr;

	// First failure of a chain of creation calls, named for the message.
	class Steps
	{
	public:
		Steps& operator()(HRESULT a_result, const char* a_what)
		{
			if (error.empty() && FAILED(a_result)) {
				error = std::format("{}: {:#010x}", a_what, static_cast<std::uint32_t>(a_result));
			}
			return *this;
		}
		[[nodiscard]] bool Failed() const { return !error.empty(); }

		// members
		std::string error;
	};

	[[nodiscard]] inline DXGI_FORMAT ToDXGI(Format a_format)
	{
		return a_format == Format::kBGRA8 ? DXGI_FORMAT_B8G8R8A8_UNORM : DXGI_FORMAT_R8G8B8A8_UNORM;
	}

	// Null: not an 8-bit RGBA / BGRA texture.
	[[nodiscard]] std::optional<Format> FromDXGI(DXGI_FORMAT a_format);
	[[nodiscard]] bool                  OnDevice(ID3D11DeviceChild* a_object, ID3D11DeviceChild* a_other);
}
