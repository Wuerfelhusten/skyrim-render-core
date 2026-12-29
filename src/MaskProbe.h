#pragma once
#include "D3D.h"

#include <expected>
#include <span>
#include <string>

namespace render::detail
{
	// Tells a complex material's mask, which holds reflection, gloss, metal and height, from a plain
	// one. Done on the GPU, which leaves its answers in a texture for the model shader to read, so
	// nothing waits. The test follows PGPatcher by hakasapl (GPL-3.0).
	class MaskProbe
	{
	public:
		static constexpr UINT MAX_MASKS = 64;  // of one picture, one texel each

		[[nodiscard]] static std::expected<MaskProbe, std::string> Create(ID3D11Device* a_device);

		// Whether the format can hold a height at all. If not, it's a plain mask.
		[[nodiscard]] static bool HasAlpha(ID3D11ShaderResourceView* a_mask);

		// Writes 1 for a complex mask and 0 for a plain one, in the order given. Leaves its target unbound.
		void Record(ID3D11DeviceContext* a_context, std::span<ID3D11ShaderResourceView* const> a_masks, ID3D11RenderTargetView* a_answers) const;

	private:
		// members
		ComPtr<ID3D11VertexShader>      vs;
		ComPtr<ID3D11PixelShader>       ps;
		ComPtr<ID3D11RasterizerState>   raster;
		ComPtr<ID3D11DepthStencilState> depthOff;
	};
}
