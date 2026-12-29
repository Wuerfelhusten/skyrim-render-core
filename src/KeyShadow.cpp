#include "KeyShadow.h"

#include <d3dcompiler.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace render::detail
{
	using namespace DirectX;

	namespace
	{
		struct Constants
		{
			XMFLOAT4X4    viewProj;
			XMFLOAT4      uvTransform;
			float         cutoff = 0.0f;
			float         alpha = 1.0f;
			std::uint32_t cut = 0;
			std::uint32_t padding = 0;
		};
		static_assert(sizeof(Constants) % 16 == 0);

		constexpr char DEPTH_SHADER[] = R"(
cbuffer Constants : register(b0)
{
    float4x4 ViewProj;
    float4   UVTransform;
    float    Cutoff; float Alpha; uint Cut; uint Padding;
};
Texture2D    Diffuse : register(t0);
SamplerState Samp    : register(s0);
struct VS_OUT { float4 Position : SV_Position; float2 UV : TEXCOORD0; };
VS_OUT DepthVS(float3 position : POSITION, float2 uv : TEXCOORD0)
{
    VS_OUT o;
    o.Position = mul(float4(position, 1.0), ViewProj);
    o.UV       = uv * UVTransform.zw + UVTransform.xy;
    return o;
}
void DepthPS(VS_OUT i)
{
    if (Cut && Diffuse.Sample(Samp, i.UV).a * Alpha <= Cutoff) discard;
}
)";

		// A blended shape's faint parts would cast as if solid. A split one's strong strands do cast.
		bool Casts(const Mesh& a_mesh) { return !a_mesh.effect && (!a_mesh.blendAlpha || a_mesh.split) && a_mesh.vertexBuffer && a_mesh.indexBuffer; }
	}

	void ShadowMap::Create(ID3D11Device* a_device, Steps& a_step)
	{
		D3D11_TEXTURE2D_DESC texture{};
		texture.Width = texture.Height = SIDE;
		texture.MipLevels = texture.ArraySize = 1;
		texture.Format = DXGI_FORMAT_R32_TYPELESS;
		texture.SampleDesc.Count = 1;
		texture.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
		ComPtr<ID3D11Texture2D> depth;
		a_step(a_device->CreateTexture2D(&texture, nullptr, &depth), "Key shadow map");
		if (a_step.Failed()) {
			return;
		}
		D3D11_DEPTH_STENCIL_VIEW_DESC target{};
		target.Format = DXGI_FORMAT_D32_FLOAT;
		target.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
		a_step(a_device->CreateDepthStencilView(depth.Get(), &target, &depthDSV), "Key shadow target");
		D3D11_SHADER_RESOURCE_VIEW_DESC view{};
		view.Format = DXGI_FORMAT_R32_FLOAT;
		view.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
		view.Texture2D.MipLevels = 1;
		a_step(a_device->CreateShaderResourceView(depth.Get(), &view, &depthSRV), "Key shadow view");
	}

	std::expected<KeyShadow, std::string> KeyShadow::Create(ID3D11Device* a_device)
	{
		if (!a_device) {
			return std::unexpected("Key shadow: no device");
		}
		Steps            step;
		ComPtr<ID3DBlob> vertex, pixel;
		const auto       compile = [&](const char* a_entry, const char* a_profile, ComPtr<ID3DBlob>& a_out) {
			step(D3DCompile(DEPTH_SHADER, sizeof(DEPTH_SHADER) - 1, "skyrim-render-core", nullptr, nullptr, a_entry, a_profile, 0, 0, &a_out, nullptr), a_entry);
		};
		compile("DepthVS", "vs_5_0", vertex);
		compile("DepthPS", "ps_5_0", pixel);
		if (step.Failed()) {
			return std::unexpected(step.error);
		}

		KeyShadow shadow;
		step(a_device->CreateVertexShader(vertex->GetBufferPointer(), vertex->GetBufferSize(), nullptr, &shadow.vs), "Key shadow vertex shader");
		step(a_device->CreatePixelShader(pixel->GetBufferPointer(), pixel->GetBufferSize(), nullptr, &shadow.ps), "Key shadow pixel shader");

		// The part a caller's own vertices share with the library's.
		const D3D11_INPUT_ELEMENT_DESC elements[] = {
			{ "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(Vertex, px), D3D11_INPUT_PER_VERTEX_DATA, 0 },
			{ "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(Vertex, u), D3D11_INPUT_PER_VERTEX_DATA, 0 },
		};
		step(a_device->CreateInputLayout(elements, 2, vertex->GetBufferPointer(), vertex->GetBufferSize(), &shadow.layout), "Key shadow vertex layout");

		D3D11_BUFFER_DESC buffer{};
		buffer.ByteWidth = sizeof(Constants);
		buffer.Usage = D3D11_USAGE_DYNAMIC;
		buffer.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
		buffer.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
		step(a_device->CreateBuffer(&buffer, nullptr, &shadow.constants), "Key shadow constants");

		D3D11_DEPTH_STENCIL_DESC depthState{};
		depthState.DepthEnable = TRUE;
		depthState.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
		depthState.DepthFunc = D3D11_COMPARISON_LESS;
		step(a_device->CreateDepthStencilState(&depthState, &shadow.depthWrite), "Key shadow depth state");
		D3D11_RASTERIZER_DESC raster{};
		raster.FillMode = D3D11_FILL_SOLID;
		raster.CullMode = D3D11_CULL_NONE;  // hair's cards cast from both sides
		raster.SlopeScaledDepthBias = 1.5f;
		raster.DepthClipEnable = TRUE;
		step(a_device->CreateRasterizerState(&raster, &shadow.raster), "Key shadow rasterizer");

		D3D11_SAMPLER_DESC sampler{};
		sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
		sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
		sampler.MaxLOD = D3D11_FLOAT32_MAX;
		step(a_device->CreateSamplerState(&sampler, &shadow.colourSampler), "Key shadow colour sampler");
		// Lit outside the map.
		sampler.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
		sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_BORDER;
		sampler.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL;
		std::ranges::fill(sampler.BorderColor, 1.0f);
		step(a_device->CreateSamplerState(&sampler, &shadow.sampler), "Key shadow sampler");
		if (step.Failed()) {
			return std::unexpected(step.error);
		}
		return shadow;
	}

	std::optional<KeyShadow::Placed> KeyShadow::Record(ID3D11DeviceContext* a_context, std::span<const Mesh> a_meshes, const XMFLOAT3& a_towardsLight, const ShadowMap& a_map) const
	{
		const auto  bounds = BoundsOf(a_meshes);
		const auto  light = XMLoadFloat3(&a_towardsLight);
		const float length = XMVectorGetX(XMVector3Length(light));
		if (!bounds || !std::ranges::any_of(a_meshes, Casts) || !std::isfinite(length) || length < 1e-4f) {
			return std::nullopt;
		}
		const auto  low = XMLoadFloat3(&bounds->min);
		const auto  high = XMLoadFloat3(&bounds->max);
		const auto  centre = XMVectorScale(XMVectorAdd(low, high), 0.5f);
		const float radius = std::max(XMVectorGetX(XMVector3Length(XMVectorSubtract(high, low))) * 0.5f, 1e-3f) * 1.02f;
		const auto  towards = XMVector3Normalize(light);
		const auto  up = std::abs(XMVectorGetZ(towards)) > 0.95f ? XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f) : XMVectorSet(0.0f, 0.0f, 1.0f, 0.0f);
		const auto  eye = XMVectorAdd(centre, XMVectorScale(towards, radius * 2.0f));
		const auto  matrix = XMMatrixMultiply(XMMatrixLookAtRH(eye, centre, up), XMMatrixOrthographicRH(radius * 2.0f, radius * 2.0f, radius, radius * 3.0f));
		constexpr float SIDE = static_cast<float>(ShadowMap::SIDE);
		Placed          placed;
		XMStoreFloat4x4(&placed.viewProj, XMMatrixTranspose(matrix));
		placed.texelSize = radius * 2.0f / SIDE;

		// Not both a texture and a target at once, if the last picture left it bound.
		ID3D11ShaderResourceView* const none = nullptr;
		a_context->PSSetShaderResources(9, 1, &none);

		const D3D11_VIEWPORT viewport{ 0.0f, 0.0f, SIDE, SIDE, 0.0f, 1.0f };
		a_context->OMSetRenderTargets(0, nullptr, a_map.depthDSV.Get());
		a_context->ClearDepthStencilView(a_map.depthDSV.Get(), D3D11_CLEAR_DEPTH, 1.0f, 0);
		a_context->OMSetDepthStencilState(depthWrite.Get(), 0);
		a_context->RSSetViewports(1, &viewport);
		a_context->RSSetState(raster.Get());
		a_context->IASetInputLayout(layout.Get());
		a_context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		a_context->VSSetShader(vs.Get(), nullptr, 0);
		a_context->GSSetShader(nullptr, nullptr, 0);
		a_context->HSSetShader(nullptr, nullptr, 0);
		a_context->DSSetShader(nullptr, nullptr, 0);
		a_context->PSSetShader(ps.Get(), nullptr, 0);
		a_context->VSSetConstantBuffers(0, 1, constants.GetAddressOf());
		a_context->PSSetConstantBuffers(0, 1, constants.GetAddressOf());
		a_context->PSSetSamplers(0, 1, colourSampler.GetAddressOf());

		constexpr float SPLIT = 0.5f;  // Renderer::Draw's
		for (const auto& mesh : a_meshes) {
			if (!Casts(mesh)) {
				continue;
			}
			Constants values{};
			values.viewProj = placed.viewProj;
			values.uvTransform = XMFLOAT4(mesh.uvTransform.data());
			values.cutoff = mesh.split ? std::max(mesh.cutoff, SPLIT) : mesh.cutoff;
			values.alpha = mesh.alpha;
			values.cut = mesh.useAlpha && mesh.diffuse ? 1u : 0u;
			D3D11_MAPPED_SUBRESOURCE mapped{};
			if (FAILED(a_context->Map(constants.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
				continue;
			}
			std::memcpy(mapped.pData, &values, sizeof(values));
			a_context->Unmap(constants.Get(), 0);

			const UINT                      stride = mesh.plain ? static_cast<UINT>(offsetof(Vertex, r)) : static_cast<UINT>(sizeof(Vertex));
			const UINT                      offset = 0;
			ID3D11Buffer* const             vertices = mesh.vertexBuffer.Get();
			ID3D11ShaderResourceView* const diffuse = mesh.diffuse.Get();
			a_context->IASetVertexBuffers(0, 1, &vertices, &stride, &offset);
			a_context->IASetIndexBuffer(mesh.indexBuffer.Get(), DXGI_FORMAT_R32_UINT, 0);
			a_context->PSSetShaderResources(0, 1, &diffuse);
			a_context->DrawIndexed(mesh.indexCount, 0, 0);
		}
		a_context->PSSetShaderResources(0, 1, &none);
		a_context->OMSetRenderTargets(0, nullptr, nullptr);
		return placed;
	}
}
