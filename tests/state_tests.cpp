// Drawing in the middle of somebody else's frame: neither side may notice the other's state.
#include "Rig.h"
#include "Scenes.h"

#include <d3d11_1.h>
#include <d3dcompiler.h>

#include <array>

namespace
{
	constexpr char SHADERS[] = R"(
struct Corner { float4 position : SV_Position; };
struct Factors { float edge[3] : SV_TessFactor; float inside : SV_InsideTessFactor; };
Corner VS(float4 position : POSITION) { Corner o; o.position = position; return o; }
float4 PS() : SV_Target { return 1; }
[maxvertexcount(1)] void GS(triangle Corner i[3], inout TriangleStream<Corner> o) {}
Factors Constant() { return (Factors)0; }
[domain("tri")] [partitioning("integer")] [outputtopology("triangle_cw")] [outputcontrolpoints(3)] [patchconstantfunc("Constant")]
Corner HS(InputPatch<Corner, 3> i, uint n : SV_OutputControlPointID) { return i[n]; }
[domain("tri")] Corner DS(Factors f, float3 at : SV_DomainLocation, const OutputPatch<Corner, 3> i) { return (Corner)0; }
)";

	ComPtr<ID3DBlob> Compile(const char* a_entry, const char* a_profile)
	{
		ComPtr<ID3DBlob> code, errors;
		Require(SUCCEEDED(D3DCompile(SHADERS, sizeof(SHADERS) - 1, nullptr, nullptr, nullptr, a_entry, a_profile, 0, 0, &code, &errors)), errors ? static_cast<const char*>(errors->GetBufferPointer()) : a_entry);
		return code;
	}

	// Something of its own in every place Draw() touches, chosen so that drawing with it goes wrong.
	class ForeignState
	{
	public:
		explicit ForeignState(const Rig& a_rig) :
			context(a_rig.context)
		{
			auto* const d3d = a_rig.d3d;
			const auto  made = [](HRESULT a_result) { Require(SUCCEEDED(a_result), "foreign state"); };

			const auto vertexCode = Compile("VS", "vs_5_0"), pixelCode = Compile("PS", "ps_5_0"), geometryCode = Compile("GS", "gs_5_0"), hullCode = Compile("HS", "hs_5_0"), domainCode = Compile("DS", "ds_5_0");
			made(d3d->CreateVertexShader(vertexCode->GetBufferPointer(), vertexCode->GetBufferSize(), nullptr, &vs));
			made(d3d->CreatePixelShader(pixelCode->GetBufferPointer(), pixelCode->GetBufferSize(), nullptr, &ps));
			made(d3d->CreateGeometryShader(geometryCode->GetBufferPointer(), geometryCode->GetBufferSize(), nullptr, &gs));
			made(d3d->CreateHullShader(hullCode->GetBufferPointer(), hullCode->GetBufferSize(), nullptr, &hs));
			made(d3d->CreateDomainShader(domainCode->GetBufferPointer(), domainCode->GetBufferSize(), nullptr, &ds));
			const D3D11_INPUT_ELEMENT_DESC element{ "POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 };
			made(d3d->CreateInputLayout(&element, 1, vertexCode->GetBufferPointer(), vertexCode->GetBufferSize(), &layout));

			const D3D11_RASTERIZER_DESC rasterDesc{ D3D11_FILL_WIREFRAME, D3D11_CULL_BACK };
			made(d3d->CreateRasterizerState(&rasterDesc, &raster));
			D3D11_BLEND_DESC blendDesc{};
			blendDesc.AlphaToCoverageEnable = TRUE;
			made(d3d->CreateBlendState(&blendDesc, &blend));
			const D3D11_DEPTH_STENCIL_DESC depthDesc{ TRUE, D3D11_DEPTH_WRITE_MASK_ZERO, D3D11_COMPARISON_NEVER };
			made(d3d->CreateDepthStencilState(&depthDesc, &depth));
			const D3D11_SAMPLER_DESC samplerDesc{ D3D11_FILTER_MIN_MAG_MIP_POINT, D3D11_TEXTURE_ADDRESS_CLAMP, D3D11_TEXTURE_ADDRESS_CLAMP, D3D11_TEXTURE_ADDRESS_CLAMP };
			made(d3d->CreateSamplerState(&samplerDesc, &sampler));

			D3D11_BUFFER_DESC bufferDesc{ 1024, D3D11_USAGE_DEFAULT, D3D11_BIND_VERTEX_BUFFER };
			made(d3d->CreateBuffer(&bufferDesc, nullptr, &vertices));
			bufferDesc.BindFlags = D3D11_BIND_INDEX_BUFFER;
			made(d3d->CreateBuffer(&bufferDesc, nullptr, &indices));
			bufferDesc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
			made(d3d->CreateBuffer(&bufferDesc, nullptr, &vertexConstants));
			made(d3d->CreateBuffer(&bufferDesc, nullptr, &pixelConstants));

			D3D11_TEXTURE2D_DESC textureDesc{ 8, 8, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, { 1, 0 }, D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET };
			for (auto& target : targets) {
				ComPtr<ID3D11Texture2D> texture;
				made(d3d->CreateTexture2D(&textureDesc, nullptr, &texture));
				made(d3d->CreateRenderTargetView(texture.Get(), nullptr, &target));
			}
			ComPtr<ID3D11Texture2D> texture;
			textureDesc.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
			textureDesc.BindFlags = D3D11_BIND_DEPTH_STENCIL;
			made(d3d->CreateTexture2D(&textureDesc, nullptr, &texture));
			made(d3d->CreateDepthStencilView(texture.Get(), nullptr, &depthView));
			textureDesc.Format = DXGI_FORMAT_R32_UINT;
			textureDesc.BindFlags = D3D11_BIND_UNORDERED_ACCESS;
			made(d3d->CreateTexture2D(&textureDesc, nullptr, &texture));
			made(d3d->CreateUnorderedAccessView(texture.Get(), nullptr, &unordered));
			for (auto& view : views) {
				view = scenes::Texture(d3d, [](int, int, int) { return scenes::Byte(1, 2, 3); });
			}
		}

		void Bind() const
		{
			ID3D11RenderTargetView* const targetList[]{ targets[0].Get(), targets[1].Get() };
			context->OMSetRenderTargetsAndUnorderedAccessViews(2, targetList, depthView.Get(), 2, 1, unordered.GetAddressOf(), nullptr);
			context->RSSetViewports(2, VIEWPORTS);
			context->VSSetShader(vs.Get(), nullptr, 0);
			context->PSSetShader(ps.Get(), nullptr, 0);
			context->GSSetShader(gs.Get(), nullptr, 0);
			context->HSSetShader(hs.Get(), nullptr, 0);
			context->DSSetShader(ds.Get(), nullptr, 0);
			context->IASetInputLayout(layout.Get());
			context->IASetPrimitiveTopology(TOPOLOGY);
			context->IASetVertexBuffers(0, 1, vertices.GetAddressOf(), &STRIDE, &VERTEX_OFFSET);
			context->IASetIndexBuffer(indices.Get(), DXGI_FORMAT_R16_UINT, INDEX_OFFSET);
			context->RSSetState(raster.Get());
			context->OMSetBlendState(blend.Get(), BLEND_FACTOR, SAMPLE_MASK);
			context->OMSetDepthStencilState(depth.Get(), STENCIL_REF);
			context->VSSetConstantBuffers(0, 1, vertexConstants.GetAddressOf());
			context->PSSetConstantBuffers(0, 1, pixelConstants.GetAddressOf());
			context->PSSetSamplers(0, 1, sampler.GetAddressOf());
			for (UINT i = 0; i < views.size(); ++i) {
				auto* const view = views[i].Get();
				context->PSSetShaderResources(i, 1, &view);
			}
		}

		void CheckBound() const
		{
			// Every getter writes a reference of its own into what it is given.
			const auto same = [](const auto& a_want, const char* a_name, const auto& a_get) {
				std::remove_cvref_t<decltype(a_want)> got;
				a_get(got.GetAddressOf());
				Check(got == a_want, std::string("kept: ") + a_name);
			};
			same(vs, "vertex shader", [&](auto** a_out) { context->VSGetShader(a_out, nullptr, nullptr); });
			same(ps, "pixel shader", [&](auto** a_out) { context->PSGetShader(a_out, nullptr, nullptr); });
			same(gs, "geometry shader", [&](auto** a_out) { context->GSGetShader(a_out, nullptr, nullptr); });
			same(hs, "hull shader", [&](auto** a_out) { context->HSGetShader(a_out, nullptr, nullptr); });
			same(ds, "domain shader", [&](auto** a_out) { context->DSGetShader(a_out, nullptr, nullptr); });
			same(layout, "input layout", [&](auto** a_out) { context->IAGetInputLayout(a_out); });
			same(raster, "rasterizer", [&](auto** a_out) { context->RSGetState(a_out); });
			same(vertexConstants, "vertex constants", [&](auto** a_out) { context->VSGetConstantBuffers(0, 1, a_out); });
			same(pixelConstants, "pixel constants", [&](auto** a_out) { context->PSGetConstantBuffers(0, 1, a_out); });
			same(sampler, "sampler", [&](auto** a_out) { context->PSGetSamplers(0, 1, a_out); });
			same(depthView, "depth target", [&](auto** a_out) { context->OMGetRenderTargets(0, nullptr, a_out); });
			same(unordered, "unordered access view", [&](auto** a_out) { context->OMGetRenderTargetsAndUnorderedAccessViews(0, nullptr, nullptr, 2, 1, a_out); });

			UINT        stride = 0, offset = 0, mask = 0, stencil = 0;
			float       factor[4]{};
			DXGI_FORMAT format{};
			same(vertices, "vertex buffer", [&](auto** a_out) { context->IAGetVertexBuffers(0, 1, a_out, &stride, &offset); });
			Check(stride == STRIDE && offset == VERTEX_OFFSET, "kept: stride and offset");
			same(indices, "index buffer", [&](auto** a_out) { context->IAGetIndexBuffer(a_out, &format, &offset); });
			Check(format == DXGI_FORMAT_R16_UINT && offset == INDEX_OFFSET, "kept: index format and offset");
			same(blend, "blend state", [&](auto** a_out) { context->OMGetBlendState(a_out, factor, &mask); });
			Check(std::ranges::equal(factor, BLEND_FACTOR) && mask == SAMPLE_MASK, "kept: blend factor and sample mask");
			same(depth, "depth state", [&](auto** a_out) { context->OMGetDepthStencilState(a_out, &stencil); });
			Check(stencil == STENCIL_REF, "kept: stencil reference");
			D3D11_PRIMITIVE_TOPOLOGY topology{};
			context->IAGetPrimitiveTopology(&topology);
			Check(topology == TOPOLOGY, "kept: topology");
			D3D11_VIEWPORT viewports[3]{};
			UINT           count = 3;
			context->RSGetViewports(&count, viewports);
			Check(count == 2 && viewports[0].Width == VIEWPORTS[0].Width && viewports[1].Width == VIEWPORTS[1].Width, "kept: viewports");

			ID3D11RenderTargetView* boundTargets[8]{};
			context->OMGetRenderTargets(8, boundTargets, nullptr);
			Check(boundTargets[0] == targets[0].Get() && boundTargets[1] == targets[1].Get() && !boundTargets[2], "kept: targets");
			ID3D11ShaderResourceView* boundViews[11]{};
			context->PSGetShaderResources(0, 11, boundViews);
			for (std::size_t i = 0; i < views.size(); ++i) {
				Check(boundViews[i] == views[i].Get(), "kept: texture " + std::to_string(i));
			}
			for (auto* target : boundTargets) {
				if (target) {
					target->Release();
				}
			}
			for (auto* view : boundViews) {
				if (view) {
					view->Release();
				}
			}
		}

		// Of everything that is bound, to find a leak.
		[[nodiscard]] std::vector<ULONG> References() const
		{
			std::vector<IUnknown*> objects{ vs.Get(), ps.Get(), gs.Get(), hs.Get(), ds.Get(), layout.Get(), raster.Get(), blend.Get(), depth.Get(), sampler.Get(), vertices.Get(), indices.Get(),
				                            vertexConstants.Get(), pixelConstants.Get(), targets[0].Get(), targets[1].Get(), depthView.Get(), unordered.Get() };
			for (const auto& view : views) {
				objects.push_back(view.Get());
			}
			std::vector<ULONG> counts;
			for (auto* object : objects) {
				object->AddRef();
				counts.push_back(object->Release());
			}
			return counts;
		}

	private:
		static constexpr UINT                     STRIDE = 16, VERTEX_OFFSET = 32, INDEX_OFFSET = 8, SAMPLE_MASK = 5, STENCIL_REF = 7;
		static constexpr float                    BLEND_FACTOR[4]{ 0.1f, 0.2f, 0.3f, 0.4f };
		static constexpr D3D11_VIEWPORT           VIEWPORTS[2]{ { 1, 2, 3, 4, 0, 1 }, { 0, 0, 7, 8, 0, 1 } };
		static constexpr D3D11_PRIMITIVE_TOPOLOGY TOPOLOGY = D3D11_PRIMITIVE_TOPOLOGY_3_CONTROL_POINT_PATCHLIST;

		// members
		ID3D11DeviceContext*                                 context;
		ComPtr<ID3D11VertexShader>                           vs;
		ComPtr<ID3D11PixelShader>                            ps;
		ComPtr<ID3D11GeometryShader>                         gs;
		ComPtr<ID3D11HullShader>                             hs;
		ComPtr<ID3D11DomainShader>                           ds;
		ComPtr<ID3D11InputLayout>                            layout;
		ComPtr<ID3D11RasterizerState>                        raster;
		ComPtr<ID3D11BlendState>                             blend;
		ComPtr<ID3D11DepthStencilState>                      depth;
		ComPtr<ID3D11SamplerState>                           sampler;
		ComPtr<ID3D11Buffer>                                 vertices, indices, vertexConstants, pixelConstants;
		std::array<ComPtr<ID3D11RenderTargetView>, 2>        targets;
		ComPtr<ID3D11DepthStencilView>                       depthView;
		ComPtr<ID3D11UnorderedAccessView>                    unordered;
		std::array<render::Ref<ID3D11ShaderResourceView>, 11> views;
	};

	void TestDrawIgnoresForeignState(const Rig& a_rig, const ForeignState& a_foreign)
	{
		const auto ball = scenes::Upload(a_rig.d3d, scenes::Ball(10));
		auto       scene = Front({ &ball, 1 });
		for (const bool transparent : { true, false }) {
			scene.transparent = transparent;
			a_rig.context->ClearState();
			const auto clean = a_rig.Shot(scene);
			a_foreign.Bind();
			Check(Difference(clean, a_rig.Shot(scene)) == 0, transparent ? "drawing ignores the state it finds" : "so does the backdrop");
		}
		a_rig.context->ClearState();
	}

	void TestGuardRestores(const Rig& a_rig, const ForeignState& a_foreign)
	{
		const auto ball = scenes::Upload(a_rig.d3d, scenes::Ball(10));
		a_foreign.Bind();
		a_foreign.CheckBound();
		const auto before = a_foreign.References();
		{
			const render::StateGuard guard(a_rig.context);
			(void)a_rig.Shot(Front({ &ball, 1 }));
		}
		a_foreign.CheckBound();
		Check(before == a_foreign.References(), "the guard keeps no reference");
		a_rig.context->ClearState();
	}

	// Then there is no slot left for an unordered access view.
	void TestAllTargets(const Rig& a_rig)
	{
		std::vector<render::Surface>                  surfaces;
		std::array<ComPtr<ID3D11RenderTargetView>, 8> targets;
		std::array<ID3D11RenderTargetView*, 8>        list{}, after{};
		for (std::size_t i = 0; i < targets.size(); ++i) {
			surfaces.push_back(render::Surface::Create(a_rig.d3d, 8, 8).value());
			Require(SUCCEEDED(a_rig.d3d->CreateRenderTargetView(surfaces.back().Texture(), nullptr, &targets[i])), "target");
			list[i] = targets[i].Get();
		}
		a_rig.context->OMSetRenderTargets(8, list.data(), nullptr);
		{
			const render::StateGuard guard(a_rig.context);
			(void)a_rig.Shot(Front({}));
		}
		a_rig.context->OMGetRenderTargets(8, after.data(), nullptr);
		Check(after == list, "all eight targets are kept");
		for (auto* target : after) {
			if (target) {
				target->Release();
			}
		}
		a_rig.context->ClearState();
	}

	void TestConstantRanges(const Rig& a_rig)
	{
		ComPtr<ID3D11DeviceContext1> context;
		Require(SUCCEEDED(a_rig.context->QueryInterface(IID_PPV_ARGS(&context))), "Direct3D 11.1");
		const D3D11_BUFFER_DESC desc{ 1024, D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER };
		ComPtr<ID3D11Buffer>    buffer, vertex, pixel;
		Require(SUCCEEDED(a_rig.d3d->CreateBuffer(&desc, nullptr, &buffer)), "constants");
		constexpr UINT VERTEX_FIRST = 16, PIXEL_FIRST = 32, COUNT = 16;
		context->VSSetConstantBuffers1(0, 1, buffer.GetAddressOf(), &VERTEX_FIRST, &COUNT);
		context->PSSetConstantBuffers1(0, 1, buffer.GetAddressOf(), &PIXEL_FIRST, &COUNT);
		{
			const render::StateGuard guard(a_rig.context);
			(void)a_rig.Shot(Front({}));
		}
		UINT first = 0, count = 0;
		context->VSGetConstantBuffers1(0, 1, &vertex, &first, &count);
		Check(vertex == buffer && first == VERTEX_FIRST && count == COUNT, "the vertex shader's range of constants is kept");
		context->PSGetConstantBuffers1(0, 1, &pixel, &first, &count);
		Check(pixel == buffer && first == PIXEL_FIRST && count == COUNT, "the pixel shader's range of constants is kept");
		context->ClearState();
	}

	void TestPredication(const Rig& a_rig)
	{
		const D3D11_QUERY_DESC  desc{ D3D11_QUERY_OCCLUSION_PREDICATE };
		ComPtr<ID3D11Predicate> hidden, after;
		Require(SUCCEEDED(a_rig.d3d->CreatePredicate(&desc, &hidden)), "predicate");
		a_rig.context->Begin(hidden.Get());
		a_rig.context->End(hidden.Get());
		BOOL seen = TRUE;
		while (a_rig.context->GetData(hidden.Get(), &seen, sizeof(seen), 0) == S_FALSE) {
		}

		const auto ball = scenes::Upload(a_rig.d3d, scenes::Ball(10));
		auto       surface = render::Surface::Create(a_rig.d3d, 64, 64).value();
		// Skips all that is drawn while nothing was seen.
		a_rig.context->SetPredication(hidden.Get(), FALSE);
		{
			const render::StateGuard guard(a_rig.context);
			Check(a_rig.renderer->Draw(a_rig.context, Front({ &ball, 1 }), surface), "draw");
		}
		BOOL value = TRUE;
		a_rig.context->GetPredication(&after, &value);
		Check(after == hidden && !value, "the predicate is kept");
		a_rig.context->SetPredication(nullptr, FALSE);
		Check(Centre(a_rig.Read(surface), kAlpha) == 255, "it does not skip what is drawn under a guard");
	}
}

int main()
{
	const render::StateGuard nothing(nullptr);  // allowed: the game's context is null at first
	const auto               rig = Rig::Software();
	const ForeignState       foreign(rig);
	TestDrawIgnoresForeignState(rig, foreign);
	TestGuardRestores(rig, foreign);
	TestAllTargets(rig);
	TestConstantRanges(rig);
	TestPredication(rig);
	return Finish("state");
}
