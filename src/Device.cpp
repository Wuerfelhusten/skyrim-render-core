#include "render/Device.h"

#include "D3D.h"

namespace render
{
	namespace
	{
		// From the system folder: a d3d11.dll in the game's (ENB, ReShade) would wrap this device too.
		[[nodiscard]] PFN_D3D11_CREATE_DEVICE SystemCreateDevice()
		{
			static const auto create = []() -> PFN_D3D11_CREATE_DEVICE {
				wchar_t    folder[MAX_PATH]{};
				const auto length = GetSystemDirectoryW(folder, MAX_PATH);
				if (!length || length >= MAX_PATH) {
					return nullptr;
				}
				const auto library = LoadLibraryW((std::wstring(folder, length) + L"\\d3d11.dll").c_str());
				return library ? reinterpret_cast<PFN_D3D11_CREATE_DEVICE>(GetProcAddress(library, "D3D11CreateDevice")) : nullptr;
			}();
			return create ? create : &D3D11CreateDevice;
		}
	}

	std::expected<PrivateDevice, std::string> PrivateDevice::Create(bool a_software, bool a_debug)
	{
		// Deferred contexts work on it as well, so it is not created single-threaded.
		const UINT                  flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT | (a_debug ? D3D11_CREATE_DEVICE_DEBUG : 0u);
		constexpr D3D_FEATURE_LEVEL LEVEL = D3D_FEATURE_LEVEL_11_0;
		HRESULT                     result = E_FAIL;
		for (const auto type : { D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP }) {
			if (a_software && type == D3D_DRIVER_TYPE_HARDWARE) {
				continue;
			}
			PrivateDevice out;
			result = SystemCreateDevice()(nullptr, type, nullptr, flags, &LEVEL, 1, D3D11_SDK_VERSION, out.device.Put(), nullptr, out.context.Put());
			if (SUCCEEDED(result)) {
				out.software = type == D3D_DRIVER_TYPE_WARP;
				return out;
			}
		}
		detail::Steps step;
		return std::unexpected(step(result, "Private device").error);
	}
}
