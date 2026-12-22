#pragma once
#include "D3D.h"

namespace render
{
	struct Surface::State
	{
		detail::ComPtr<ID3D11Texture2D>          colour;
		detail::ComPtr<ID3D11Texture2D>          depth;
		detail::ComPtr<ID3D11Texture2D>          picture;
		detail::ComPtr<ID3D11RenderTargetView>   colourRTV;
		detail::ComPtr<ID3D11RenderTargetView>   pictureRTV;
		detail::ComPtr<ID3D11ShaderResourceView> colourSRV;
		detail::ComPtr<ID3D11ShaderResourceView> pictureSRV;
		detail::ComPtr<ID3D11DepthStencilView>   depthDSV;
		detail::ComPtr<ID3D11Buffer>             constants;
		std::uint32_t                            width = 0;
		std::uint32_t                            height = 0;
		std::uint32_t                            supersample = 1;
		Format                                   format = Format::kRGBA8;
	};
}
