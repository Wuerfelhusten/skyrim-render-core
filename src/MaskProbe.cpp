#include "MaskProbe.h"

#include <d3dcompiler.h>

#include <string_view>

namespace render::detail
{
	namespace
	{
		// Loaded from the top mip rather than sampled, as a small mip averages thin metal trim away.
		// An opaque alpha holds no height. A grey mask with an alpha is an ordinary one saved in the
		// wrong format, and read as complex it would turn all of its shine to metal.
		constexpr char PROBE_SHADER[] = R"(
Texture2D Mask : register(t0);
float4 ProbeVS(uint id : SV_VertexID) : SV_Position
{
    return float4(id == 2 ? 3 : -1, id == 1 ? 3 : -1, 0, 1);
}
float4 ProbePS(float4 position : SV_Position) : SV_Target
{
    const uint SIDE = 64;
    uint width, height;
    Mask.GetDimensions(width, height);
    uint opaque = 0, coloured = 0;
    [loop] for (uint y = 0; y < SIDE; ++y) {
        [loop] for (uint x = 0; x < SIDE; ++x) {
            float4 t  = Mask.Load(int3(uint2(x, y) * uint2(width, height) / SIDE, 0));
            opaque   += t.a > 0.998 ? 1 : 0;
            coloured += max(abs(t.r - t.g), abs(t.r - t.b)) > 8.5 / 255.0 ? 1 : 0;  // block compression shifts a grey a little
        }
    }
    return opaque * 2 <= SIDE * SIDE && coloured * 100 >= SIDE * SIDE ? 1.0 : 0.0;
}
)";
	}

	std::expected<MaskProbe, std::string> MaskProbe::Create(ID3D11Device* a_device)
	{
		if (!a_device) {
			return std::unexpected("Mask probe: no device");
		}
		Steps            step;
		ComPtr<ID3DBlob> vertex, pixel;
		const auto       compile = [&](const char* a_entry, const char* a_profile, ComPtr<ID3DBlob>& a_out) {
			step(D3DCompile(PROBE_SHADER, sizeof(PROBE_SHADER) - 1, "skyrim-render-core", nullptr, nullptr, a_entry, a_profile, 0, 0, &a_out, nullptr), a_entry);
		};
		compile("ProbeVS", "vs_5_0", vertex);
		compile("ProbePS", "ps_5_0", pixel);
		if (step.Failed()) {
			return std::unexpected(step.error);
		}

		MaskProbe probe;
		step(a_device->CreateVertexShader(vertex->GetBufferPointer(), vertex->GetBufferSize(), nullptr, &probe.vs), "Mask probe vertex shader");
		step(a_device->CreatePixelShader(pixel->GetBufferPointer(), pixel->GetBufferSize(), nullptr, &probe.ps), "Mask probe pixel shader");

		D3D11_RASTERIZER_DESC raster{};
		raster.FillMode = D3D11_FILL_SOLID;
		raster.CullMode = D3D11_CULL_NONE;
		raster.DepthClipEnable = TRUE;
		step(a_device->CreateRasterizerState(&raster, &probe.raster), "Mask probe rasterizer");
		D3D11_DEPTH_STENCIL_DESC depth{};
		depth.DepthFunc = D3D11_COMPARISON_ALWAYS;  // zero is no comparison
		step(a_device->CreateDepthStencilState(&depth, &probe.depthOff), "Mask probe depth state");
		if (step.Failed()) {
			return std::unexpected(step.error);
		}
		return probe;
	}

	bool MaskProbe::HasAlpha(ID3D11ShaderResourceView* a_mask)
	{
		if (!a_mask) {
			return false;
		}
		D3D11_SHADER_RESOURCE_VIEW_DESC desc{};
		a_mask->GetDesc(&desc);
		if (desc.ViewDimension != D3D11_SRV_DIMENSION_TEXTURE2D) {
			return false;
		}
		switch (desc.Format) {
		case DXGI_FORMAT_BC2_UNORM:
		case DXGI_FORMAT_BC2_UNORM_SRGB:
		case DXGI_FORMAT_BC3_UNORM:
		case DXGI_FORMAT_BC3_UNORM_SRGB:
		case DXGI_FORMAT_BC7_UNORM:
		case DXGI_FORMAT_BC7_UNORM_SRGB:
		case DXGI_FORMAT_R8G8B8A8_UNORM:
		case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
		case DXGI_FORMAT_B8G8R8A8_UNORM:
		case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
		case DXGI_FORMAT_R10G10B10A2_UNORM:
		case DXGI_FORMAT_R16G16B16A16_UNORM:
		case DXGI_FORMAT_R16G16B16A16_FLOAT:
			return true;
		default:
			return false;
		}
	}

	void MaskProbe::Record(ID3D11DeviceContext* a_context, std::span<ID3D11ShaderResourceView* const> a_masks, ID3D11RenderTargetView* a_answers) const
	{
		a_context->OMSetRenderTargets(1, &a_answers, nullptr);
		a_context->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
		a_context->OMSetDepthStencilState(depthOff.Get(), 0);
		a_context->RSSetState(raster.Get());
		a_context->IASetInputLayout(nullptr);
		a_context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		a_context->VSSetShader(vs.Get(), nullptr, 0);
		a_context->GSSetShader(nullptr, nullptr, 0);
		a_context->HSSetShader(nullptr, nullptr, 0);
		a_context->DSSetShader(nullptr, nullptr, 0);
		a_context->PSSetShader(ps.Get(), nullptr, 0);
		for (std::size_t i = 0; i < a_masks.size() && i < MAX_MASKS; ++i) {
			const D3D11_VIEWPORT texel{ static_cast<float>(i), 0.0f, 1.0f, 1.0f, 0.0f, 1.0f };
			a_context->RSSetViewports(1, &texel);
			a_context->PSSetShaderResources(0, 1, &a_masks[i]);
			a_context->Draw(3, 0);
		}
		ID3D11ShaderResourceView* const none = nullptr;
		a_context->PSSetShaderResources(0, 1, &none);
		a_context->OMSetRenderTargets(0, nullptr, nullptr);
	}
}
