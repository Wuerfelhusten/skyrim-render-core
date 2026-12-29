#include "D3D.h"

#include <d3d11_1.h>

#include <algorithm>

namespace render
{
	namespace
	{
		// The buffer of slot 0 and the part of it that is bound.
		struct ConstantBuffer
		{
			// All of it, as the calls without a range bind it
			static constexpr UINT WHOLE = D3D11_REQ_CONSTANT_BUFFER_ELEMENT_COUNT;

			[[nodiscard]] bool Partial() const { return buffer && (first || count != WHOLE); }

			// members
			ID3D11Buffer* buffer = nullptr;
			UINT          first = 0;
			UINT          count = WHOLE;
		};
	}

	struct StateGuard::State
	{
		// What Draw() binds, from slot 0
		static constexpr UINT SAMPLERS = 2;
		static constexpr UINT TEXTURES = 11;

		// Every target, as a caller mid-frame may have the game's several bound at once
		ID3D11RenderTargetView*    rtvs[D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT]{};
		ID3D11DepthStencilView*    dsv = nullptr;
		ID3D11UnorderedAccessView* uavs[D3D11_PS_CS_UAV_REGISTER_COUNT]{};
		D3D11_VIEWPORT             viewports[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE]{};
		UINT                       viewportCount = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
		ID3D11VertexShader*        vs = nullptr;
		ID3D11PixelShader*         ps = nullptr;
		ID3D11GeometryShader*      gs = nullptr;
		ID3D11HullShader*          hs = nullptr;
		ID3D11DomainShader*        ds = nullptr;
		ID3D11InputLayout*         layout = nullptr;
		D3D11_PRIMITIVE_TOPOLOGY   topology{};
		ID3D11RasterizerState*     raster = nullptr;
		ID3D11BlendState*          blend = nullptr;
		float                      blendFactor[4]{};
		UINT                       sampleMask = 0;
		ID3D11DepthStencilState*   depth = nullptr;
		UINT                       stencilRef = 0;
		ID3D11Buffer*              vb = nullptr;
		UINT                       stride = 0, offset = 0;
		ID3D11Buffer*              ib = nullptr;
		DXGI_FORMAT                ibFormat{};
		UINT                       ibOffset = 0;
		ConstantBuffer             vsCb;
		ConstantBuffer             psCb;
		ID3D11SamplerState*        samplers[SAMPLERS]{};
		ID3D11ShaderResourceView*  srvs[TEXTURES]{};
		ID3D11Predicate*           predicate = nullptr;
		BOOL                       predicateValue = FALSE;

		explicit State(ID3D11DeviceContext* a_ctx) :
			ctx(a_ctx)
		{
			(void)ctx->QueryInterface(IID_PPV_ARGS(&ranges));
			ctx->OMGetRenderTargetsAndUnorderedAccessViews(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, rtvs, &dsv, 0, D3D11_PS_CS_UAV_REGISTER_COUNT, uavs);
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
			if (ranges) {
				ranges->VSGetConstantBuffers1(0, 1, &vsCb.buffer, &vsCb.first, &vsCb.count);
				ranges->PSGetConstantBuffers1(0, 1, &psCb.buffer, &psCb.first, &psCb.count);
			} else {
				ctx->VSGetConstantBuffers(0, 1, &vsCb.buffer);
				ctx->PSGetConstantBuffers(0, 1, &psCb.buffer);
			}
			ctx->PSGetSamplers(0, SAMPLERS, samplers);
			ctx->PSGetShaderResources(0, TEXTURES, srvs);
			ctx->GetPredication(&predicate, &predicateValue);
			ctx->SetPredication(nullptr, FALSE);
		}

		~State()
		{
			RestoreTargets();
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
			if (vsCb.Partial()) {
				ranges->VSSetConstantBuffers1(0, 1, &vsCb.buffer, &vsCb.first, &vsCb.count);
			} else {
				ctx->VSSetConstantBuffers(0, 1, &vsCb.buffer);
			}
			if (psCb.Partial()) {
				ranges->PSSetConstantBuffers1(0, 1, &psCb.buffer, &psCb.first, &psCb.count);
			} else {
				ctx->PSSetConstantBuffers(0, 1, &psCb.buffer);
			}
			ctx->PSSetSamplers(0, SAMPLERS, samplers);
			ctx->PSSetShaderResources(0, TEXTURES, srvs);
			ctx->SetPredication(predicate, predicateValue);

			for (auto* r : rtvs) {
				if (r) {
					r->Release();
				}
			}
			for (auto* u : uavs) {
				if (u) {
					u->Release();
				}
			}
			for (auto* s : samplers) {
				if (s) {
					s->Release();
				}
			}
			for (auto* t : srvs) {
				if (t) {
					t->Release();
				}
			}
			IUnknown* held[] = { predicate, dsv, vs, ps, gs, hs, ds, layout, raster, blend, depth, vb, ib, vsCb.buffer, psCb.buffer };
			for (auto* h : held) {
				if (h) {
					h->Release();
				}
			}
		}

		void RestoreTargets()
		{
			// Both share the slots, and the views of either kind start where the targets end
			UINT targets = D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT;
			while (targets && !rtvs[targets - 1]) {
				--targets;
			}
			if (targets == D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT) {
				ctx->OMSetRenderTargets(targets, rtvs, dsv);
				return;
			}
			UINT counts[D3D11_PS_CS_UAV_REGISTER_COUNT];
			std::ranges::fill(counts, ~0u);  // keeps the append and counter values
			ctx->OMSetRenderTargetsAndUnorderedAccessViews(targets, rtvs, dsv, targets, D3D11_PS_CS_UAV_REGISTER_COUNT - targets, uavs + targets, counts);
		}

		ID3D11DeviceContext*                 ctx;
		detail::ComPtr<ID3D11DeviceContext1> ranges;  // null before Direct3D 11.1
	};

	StateGuard::StateGuard(ID3D11DeviceContext* a_context) :
		state(a_context ? std::make_unique<State>(a_context) : nullptr) {}
	StateGuard::~StateGuard() = default;
}
