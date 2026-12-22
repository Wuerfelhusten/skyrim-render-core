#include "D3D.h"

namespace render
{
	struct StateGuard::State
	{
		// Every target, as a caller mid-frame may have the game's several bound at once
		ID3D11RenderTargetView*   rtvs[D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT]{};
		ID3D11DepthStencilView*   dsv = nullptr;
		D3D11_VIEWPORT            viewports[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE]{};
		UINT                      viewportCount = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
		ID3D11VertexShader*       vs = nullptr;
		ID3D11PixelShader*        ps = nullptr;
		ID3D11GeometryShader*     gs = nullptr;
		ID3D11HullShader*         hs = nullptr;
		ID3D11DomainShader*       ds = nullptr;
		ID3D11InputLayout*        layout = nullptr;
		D3D11_PRIMITIVE_TOPOLOGY  topology{};
		ID3D11RasterizerState*    raster = nullptr;
		ID3D11BlendState*         blend = nullptr;
		float                     blendFactor[4]{};
		UINT                      sampleMask = 0;
		ID3D11DepthStencilState*  depth = nullptr;
		UINT                      stencilRef = 0;
		ID3D11Buffer*             vb = nullptr;
		UINT                      stride = 0, offset = 0;
		ID3D11Buffer*             ib = nullptr;
		DXGI_FORMAT               ibFormat{};
		UINT                      ibOffset = 0;
		ID3D11Buffer*             vsCb = nullptr;
		ID3D11Buffer*             psCb = nullptr;
		ID3D11SamplerState*       sampler = nullptr;
		ID3D11ShaderResourceView* srvs[8]{};

		explicit State(ID3D11DeviceContext* a_ctx) :
			ctx(a_ctx)
		{
			ctx->OMGetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, rtvs, &dsv);
			ctx->RSGetViewports(&viewportCount, viewports);
			ctx->VSGetShader(&vs, nullptr, nullptr);
			ctx->PSGetShader(&ps, nullptr, nullptr);
			ctx->GSGetShader(&gs, nullptr, nullptr);
			ctx->HSGetShader(&hs, nullptr, nullptr);
			ctx->DSGetShader(&ds, nullptr, nullptr);
			ctx->IAGetInputLayout(&layout);
			ctx->IAGetPrimitiveTopology(&topology);
			ctx->RSGetState(&raster);
			ctx->OMGetBlendState(&blend, blendFactor, &sampleMask);
			ctx->OMGetDepthStencilState(&depth, &stencilRef);
			ctx->IAGetVertexBuffers(0, 1, &vb, &stride, &offset);
			ctx->IAGetIndexBuffer(&ib, &ibFormat, &ibOffset);
			ctx->VSGetConstantBuffers(0, 1, &vsCb);
			ctx->PSGetConstantBuffers(0, 1, &psCb);
			ctx->PSGetSamplers(0, 1, &sampler);
			ctx->PSGetShaderResources(0, 8, srvs);
		}

		~State()
		{
			ctx->OMSetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, rtvs, dsv);
			ctx->RSSetViewports(viewportCount, viewports);
			ctx->VSSetShader(vs, nullptr, 0);
			ctx->PSSetShader(ps, nullptr, 0);
			ctx->GSSetShader(gs, nullptr, 0);
			ctx->HSSetShader(hs, nullptr, 0);
			ctx->DSSetShader(ds, nullptr, 0);
			ctx->IASetInputLayout(layout);
			ctx->IASetPrimitiveTopology(topology);
			ctx->RSSetState(raster);
			ctx->OMSetBlendState(blend, blendFactor, sampleMask);
			ctx->OMSetDepthStencilState(depth, stencilRef);
			ctx->IASetVertexBuffers(0, 1, &vb, &stride, &offset);
			ctx->IASetIndexBuffer(ib, ibFormat, ibOffset);
			ctx->VSSetConstantBuffers(0, 1, &vsCb);
			ctx->PSSetConstantBuffers(0, 1, &psCb);
			ctx->PSSetSamplers(0, 1, &sampler);
			ctx->PSSetShaderResources(0, 8, srvs);

			for (auto* r : rtvs) {
				if (r) {
					r->Release();
				}
			}
			IUnknown* held[] = { dsv, vs, ps, gs, hs, ds, layout, raster, blend, depth, vb, ib, vsCb, psCb, sampler, srvs[0], srvs[1], srvs[2], srvs[3], srvs[4], srvs[5], srvs[6], srvs[7] };
			for (auto* h : held) {
				if (h) {
					h->Release();
				}
			}
		}

		ID3D11DeviceContext* ctx;
	};

	StateGuard::StateGuard(ID3D11DeviceContext* a_context) :
		state(std::make_unique<State>(a_context)) {}
	StateGuard::~StateGuard() = default;
}
