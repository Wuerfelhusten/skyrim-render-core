#pragma once
#include "D3D.h"

#include <expected>
#include <string>

namespace render::detail
{
	// A plain studio to reflect, for metal with no cube map of its own to show: dark, with a large soft
	// light above, one to each side, and a faint floor. Each mip is a rougher reflection than the last.
	// +Y is up, as in the game's cube maps.
	[[nodiscard]] std::expected<ComPtr<ID3D11ShaderResourceView>, std::string> CreateStudioCube(ID3D11Device* a_device);
}
