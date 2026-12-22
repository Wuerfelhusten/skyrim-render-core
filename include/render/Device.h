#pragma once
#include "render/Ref.h"

#include <expected>
#include <string>

struct ID3D11Device;
struct ID3D11DeviceContext;

namespace render
{
	// A Direct3D 11 device apart from the game's: waiting and reading back on it never holds the
	// game up. It can't use the game's textures or buffers. One thread at a time. Not for a static
	// of a DLL: released while the process exits, it can end the process at once.
	struct PrivateDevice
	{
		// Hardware, else the software renderer (WARP). a_debug needs the Windows SDK layers.
		[[nodiscard]] static std::expected<PrivateDevice, std::string> Create(bool a_software = false, bool a_debug = false);

		Ref<ID3D11Device>        device;
		Ref<ID3D11DeviceContext> context;
		bool                     software = false;
	};
}
