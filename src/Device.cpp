#include "render/Device.h"

#include "D3D.h"

namespace render
{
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
			result = D3D11CreateDevice(nullptr, type, nullptr, flags, &LEVEL, 1, D3D11_SDK_VERSION, out.device.Put(), nullptr, out.context.Put());
			if (SUCCEEDED(result)) {
				out.software = type == D3D_DRIVER_TYPE_WARP;
				return out;
			}
		}
		detail::Steps step;
		return std::unexpected(step(result, "Private device").error);
	}
}
