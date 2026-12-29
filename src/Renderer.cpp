#include "MaskProbe.h"
#include "ModelShader.h"
#include "StudioCube.h"
#include "SurfaceShading.h"
#include "SurfaceState.h"

#include <d3dcompiler.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <ranges>
#include <vector>

namespace render
{
	using detail::ComPtr;

	namespace
	{
		struct Params
		{
			DirectX::XMFLOAT4X4 viewProj;
			DirectX::XMFLOAT3   lightDir;
			float               ambient = 0.0f;
			DirectX::XMFLOAT3   eyePos;
			float               alpha = 1.0f;
			DirectX::XMFLOAT3   tint{ 1.0f, 1.0f, 1.0f };
			float               cutoff = 0.0f;
			std::uint32_t       useTexture = 0;
			std::uint32_t       useAlpha = 0;
			std::uint32_t       useTint = 0;
			std::uint32_t       useFaceTint = 0;
			std::uint32_t       useDetail = 0;
			std::uint32_t       useNormalMap = 0;  // 1 model space, 2 tangent space
			float               specularStrength = 0.10f;
			float               specularPower = 42.0f;
			DirectX::XMFLOAT3   emissive{};
			float               emissiveStrength = 0.0f;
			float               backdropLift = 0.0f;
			std::uint32_t       twoSided = 1;
			std::uint32_t       blended = 0;
			float               ceiling = 2.0f;  // alpha at or over this isn't drawn
			std::uint32_t       useGlow = 0;
			std::uint32_t       useEnv = 0;  // 1 tinted by its surface, 2 untinted
			std::uint32_t       useEnvMask = 0;
			float               envScale = 0.0f;
			std::uint32_t       useVertexAlpha = 0;
			std::uint32_t       useEffect = 0;
			std::uint32_t       usePalette = 0;  // 1 its colour, 2 its alpha too
			std::uint32_t       useFalloff = 0;
			DirectX::XMFLOAT4   turn[3]{};  // a model space normal map's rows into the model's space
			DirectX::XMFLOAT4   effectColour{ 1.0f, 1.0f, 1.0f, 1.0f };
			DirectX::XMFLOAT4   falloffData{ 1.0f, 0.0f, 1.0f, 1.0f };
			float               effectScale = 1.0f;
			float               exposure = 1.0f;
			float               saturation = 1.0f;
			float               contrast = 1.0f;
			DirectX::XMFLOAT4   uvTransform{ 0.0f, 0.0f, 1.0f, 1.0f };  // offset, then scale
			DirectX::XMFLOAT3   skinTint{ 1.0f, 1.0f, 1.0f };
			std::uint32_t       useSkinTint = 0;
			float               keyScale = 0.0f;
			float               fillScale = 0.0f;
			float               topScale = 0.0f;
			float               rimScale = 0.0f;
			std::uint32_t       rollOff = 1;
			std::uint32_t       surfaceKind = 0;  // 1 True PBR, 2 complex material if the probe agrees, 3 skin
			float               roughnessScale = 1.0f;
			float               specularLevel = 0.04f;
			DirectX::XMFLOAT4X4 shadowViewProj{};
			float               shadowTexel = 0.0f;
			float               shadowStrength = 0.0f;
			std::uint32_t       maskIndex = 0;
			std::uint32_t       padding = 0;
		};
		static_assert(sizeof(Params) % 16 == 0);

		// Averages the larger target over a clear background with what it covers multiplied in,
		// then divides it back out, so faint edges keep their colour.
		constexpr char RESOLVE_SHADER[] = R"(
cbuffer Resolve : register(b0) { uint Side; uint3 Padding; };
Texture2D Source : register(t0);
float4 ResolveVS(uint id : SV_VertexID) : SV_Position
{
    return float4(id == 2 ? 3 : -1, id == 1 ? 3 : -1, 0, 1);
}
float4 ResolvePS(float4 position : SV_Position) : SV_Target
{
    uint2  corner = uint2(position.xy) * Side;
    float4 sum    = 0;
    for (uint y = 0; y < Side; ++y)
        for (uint x = 0; x < Side; ++x)
            sum += Source.Load(int3(corner + uint2(x, y), 0));
    return float4(sum.a > 0 ? sum.rgb / sum.a : 0, sum.a / (Side * Side));
}
)";

		struct Shaders
		{
			ComPtr<ID3DBlob> modelVS, plainVS, modelPS, backdropVS, backdropPS, resolveVS, resolvePS;
			std::string      error;
		};

		// Compiled once a process, whatever the number of devices.
		const Shaders& CompiledShaders()
		{
			static const Shaders shaders = [] {
				Shaders    s;
				const auto compile = [&](std::string_view a_source, const char* a_entry, const char* a_profile, ComPtr<ID3DBlob>& a_out) {
					ComPtr<ID3DBlob> errors;
					if (s.error.empty() && FAILED(D3DCompile(a_source.data(), a_source.size(), "skyrim-render-core", nullptr, nullptr, a_entry, a_profile, 0, 0, &a_out, &errors))) {
						s.error = std::format("{} did not compile: {}", a_entry, errors ? static_cast<const char*>(errors->GetBufferPointer()) : "");
					}
				};
				const auto model = std::string(MODEL_RESOURCES) + SURFACE_SHADING + detail::KEY_SHADOW_SHADER + MODEL_SHADER;
				compile(model, "ModelVS", "vs_5_0", s.modelVS);
				compile(model, "PlainVS", "vs_5_0", s.plainVS);
				compile(model, "ModelPS", "ps_5_0", s.modelPS);
				compile(model, "BackdropVS", "vs_5_0", s.backdropVS);
				compile(model, "BackdropPS", "ps_5_0", s.backdropPS);
				compile(RESOLVE_SHADER, "ResolveVS", "vs_5_0", s.resolveVS);
				compile(RESOLVE_SHADER, "ResolvePS", "ps_5_0", s.resolvePS);
				return s;
			}();
			return shaders;
		}

		// The black cube map of a texel or so that complex materials come with, for the game to put a live one in its place.
		bool IsPlaceholder(ID3D11ShaderResourceView* a_cube)
		{
			ComPtr<ID3D11Resource>  resource;
			ComPtr<ID3D11Texture2D> texture;
			a_cube->GetResource(&resource);
			if (FAILED(resource.As(&texture))) {
				return false;
			}
			D3D11_TEXTURE2D_DESC desc{};
			texture->GetDesc(&desc);
			return desc.Width <= 4;
		}

		// Whether its mask could be a complex material's. An eye's never is.
		bool MayBeComplex(const Mesh& a_mesh)
		{
			return a_mesh.envMap && a_mesh.envMask && a_mesh.envScale > 0.0f && !a_mesh.envMaskInAlpha && !a_mesh.envUntinted && !a_mesh.truePbr && !a_mesh.effect && detail::MaskProbe::HasAlpha(a_mesh.envMask.Get());
		}
	}

	struct Renderer::State
	{
		ComPtr<ID3D11VertexShader>       vs, plainVs, bgVs, resolveVs;
		ComPtr<ID3D11PixelShader>        ps, bgPs, resolvePs;
		ComPtr<ID3D11InputLayout>        layout, plainLayout;
		ComPtr<ID3D11Buffer>             params;
		ComPtr<ID3D11RasterizerState>    raster, rasterCullBack;
		ComPtr<ID3D11BlendState>         opaque, blend, additive;
		ComPtr<ID3D11DepthStencilState>  depthWrite, depthTest, depthOff;
		ComPtr<ID3D11SamplerState>       sampler;
		ComPtr<ID3D11ShaderResourceView> studio;  // what metal without a cube map of its own reflects
		detail::KeyShadow                shadow;
		detail::MaskProbe                probe;
	};

	Renderer::Renderer(std::unique_ptr<State> a_state) :
		state(std::move(a_state)) {}
	Renderer::Renderer(Renderer&&) noexcept = default;
	Renderer& Renderer::operator=(Renderer&&) noexcept = default;
	Renderer::~Renderer() = default;

	std::expected<Renderer, std::string> Renderer::Create(ID3D11Device* a_device)
	{
		if (!a_device) {
			return std::unexpected("Renderer: no device");
		}
		const auto& code = CompiledShaders();
		if (!code.error.empty()) {
			return std::unexpected(code.error);
		}
		auto          s = std::make_unique<State>();
		auto&         p = *s;
		detail::Steps step;
		const auto    vertex = [&](ID3DBlob* a_code, ComPtr<ID3D11VertexShader>& a_out) { step(a_device->CreateVertexShader(a_code->GetBufferPointer(), a_code->GetBufferSize(), nullptr, &a_out), "Renderer vertex shader"); };
		const auto    pixel = [&](ID3DBlob* a_code, ComPtr<ID3D11PixelShader>& a_out) { step(a_device->CreatePixelShader(a_code->GetBufferPointer(), a_code->GetBufferSize(), nullptr, &a_out), "Renderer pixel shader"); };
		vertex(code.modelVS.Get(), p.vs);
		vertex(code.plainVS.Get(), p.plainVs);
		vertex(code.backdropVS.Get(), p.bgVs);
		vertex(code.resolveVS.Get(), p.resolveVs);
		pixel(code.modelPS.Get(), p.ps);
		pixel(code.backdropPS.Get(), p.bgPs);
		pixel(code.resolvePS.Get(), p.resolvePs);

		const D3D11_INPUT_ELEMENT_DESC layout[] = {
			{ "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(Vertex, px), D3D11_INPUT_PER_VERTEX_DATA, 0 },
			{ "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(Vertex, u), D3D11_INPUT_PER_VERTEX_DATA, 0 },
			{ "NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(Vertex, nx), D3D11_INPUT_PER_VERTEX_DATA, 0 },
			{ "COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(Vertex, r), D3D11_INPUT_PER_VERTEX_DATA, 0 },
		};
		step(a_device->CreateInputLayout(layout, 4, code.modelVS->GetBufferPointer(), code.modelVS->GetBufferSize(), &p.layout), "Renderer vertex layout");
		step(a_device->CreateInputLayout(layout, 3, code.plainVS->GetBufferPointer(), code.plainVS->GetBufferSize(), &p.plainLayout), "Renderer plain vertex layout");

		const D3D11_BUFFER_DESC buffer{ sizeof(Params), D3D11_USAGE_DYNAMIC, D3D11_BIND_CONSTANT_BUFFER, D3D11_CPU_ACCESS_WRITE };
		step(a_device->CreateBuffer(&buffer, nullptr, &p.params), "Renderer constants");

		D3D11_RASTERIZER_DESC raster{ D3D11_FILL_SOLID, D3D11_CULL_NONE };
		raster.DepthClipEnable = TRUE;
		step(a_device->CreateRasterizerState(&raster, &p.raster), "Renderer rasterizer");
		// One-sided shapes culled by their winding, as the game culls them, keeping the side a triangle's (b - a) x (c - a) faces,
		// the side its exported normals face. With Frame's right-handed view and projection that side reaches the target wound
		// counter-clockwise, which D3D counts as the back with FrontCounterClockwise off, so it's the front that's culled here: culling
		// the back left only hair's insides, no eyes, and the nose. An open one-sided shape's far side isn't hidden by its near side
		// as a solid's is: ErinRace's anime nose is a patch facing into the head just under the skin, and where a strong nose slider
		// pushed it through, its far side drew as black holes the game never shows
		raster.CullMode = D3D11_CULL_FRONT;
		step(a_device->CreateRasterizerState(&raster, &p.rasterCullBack), "Renderer one-sided rasterizer");

		D3D11_BLEND_DESC blend{};
		auto&            target = blend.RenderTarget[0];
		target.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
		step(a_device->CreateBlendState(&blend, &p.opaque), "Renderer opaque state");
		target = { TRUE, D3D11_BLEND_SRC_ALPHA, D3D11_BLEND_INV_SRC_ALPHA, D3D11_BLEND_OP_ADD, D3D11_BLEND_ONE, D3D11_BLEND_INV_SRC_ALPHA, D3D11_BLEND_OP_ADD, D3D11_COLOR_WRITE_ENABLE_ALL };
		step(a_device->CreateBlendState(&blend, &p.blend), "Renderer blend state");
		target.DestBlend = D3D11_BLEND_ONE;
		target.DestBlendAlpha = D3D11_BLEND_ONE;
		step(a_device->CreateBlendState(&blend, &p.additive), "Renderer additive state");

		D3D11_DEPTH_STENCIL_DESC depth{ TRUE, D3D11_DEPTH_WRITE_MASK_ALL, D3D11_COMPARISON_LESS_EQUAL };
		step(a_device->CreateDepthStencilState(&depth, &p.depthWrite), "Renderer depth state");
		depth.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
		step(a_device->CreateDepthStencilState(&depth, &p.depthTest), "Renderer depth test state");
		depth.DepthEnable = FALSE;
		step(a_device->CreateDepthStencilState(&depth, &p.depthOff), "Renderer depth-off state");

		D3D11_SAMPLER_DESC sampler{ D3D11_FILTER_MIN_MAG_MIP_LINEAR, D3D11_TEXTURE_ADDRESS_WRAP, D3D11_TEXTURE_ADDRESS_WRAP, D3D11_TEXTURE_ADDRESS_WRAP };
		sampler.MaxLOD = D3D11_FLOAT32_MAX;
		step(a_device->CreateSamplerState(&sampler, &p.sampler), "Renderer sampler");
		if (step.Failed()) {
			return std::unexpected(step.error);
		}

		auto studio = detail::CreateStudioCube(a_device);
		auto shadow = detail::KeyShadow::Create(a_device);
		auto probe = detail::MaskProbe::Create(a_device);
		if (!studio || !shadow || !probe) {
			return std::unexpected(!studio ? studio.error() : !shadow ? shadow.error() : probe.error());
		}
		p.studio = std::move(*studio);
		p.shadow = std::move(*shadow);
		p.probe = std::move(*probe);
		return Renderer(std::move(s));
	}

	namespace
	{
		[[nodiscard]] float Graded(float a_value, float a_min, float a_max) { return std::isfinite(a_value) ? std::clamp(a_value, a_min, a_max) : 1.0f; }
	}

	bool Renderer::Draw(ID3D11DeviceContext* a_context, const Scene& a_scene, Surface& a_surface) const
	{
		if (!a_context) {
			return false;
		}
		const auto& p = *state;
		const auto& target = *a_surface.state;

		Params base{};
		DirectX::XMStoreFloat4x4(&base.viewProj, DirectX::XMMatrixTranspose(DirectX::XMLoadFloat4x4(&a_scene.view.viewProj)));
		base.eyePos = a_scene.view.eye;
		base.lightDir = a_scene.light.direction;
		base.ambient = a_scene.light.ambient;
		base.keyScale = a_scene.light.key;
		base.fillScale = a_scene.light.fill;
		base.topScale = a_scene.light.top;
		base.rimScale = a_scene.light.rim;
		base.exposure = Graded(a_scene.grade.exposure, 0.25f, 4.0f);
		base.saturation = Graded(a_scene.grade.saturation, 0.0f, 3.0f);
		base.contrast = Graded(a_scene.grade.contrast, 0.25f, 3.0f);
		base.rollOff = a_scene.grade.rollOff ? 1u : 0u;
		base.backdropLift = a_scene.backdropLift;

		// First, as both have targets of their own
		std::vector<ID3D11ShaderResourceView*> masks;
		for (const auto& mesh : a_scene.meshes) {
			if (MayBeComplex(mesh) && masks.size() < detail::MaskProbe::MAX_MASKS && !std::ranges::contains(masks, mesh.envMask.Get())) {
				masks.push_back(mesh.envMask.Get());
			}
		}
		if (!masks.empty()) {
			p.probe.Record(a_context, masks, target.masksRTV.Get());
		}
		ID3D11ShaderResourceView* shadowMap = nullptr;
		if (a_scene.light.shadow > 0.0f) {
			if (const auto placed = p.shadow.Record(a_context, a_scene.meshes, a_scene.light.direction, target.shadow)) {
				base.shadowViewProj = placed->viewProj;
				base.shadowTexel = placed->texelSize;
				base.shadowStrength = std::min(a_scene.light.shadow, 1.0f);
				shadowMap = target.shadow.depthSRV.Get();
			}
		}

		bool       complete = true;
		const auto upload = [&](const Params& a_params) {
			D3D11_MAPPED_SUBRESOURCE mapped{};
			if (FAILED(a_context->Map(p.params.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
				complete = false;
				return false;
			}
			std::memcpy(mapped.pData, &a_params, sizeof(a_params));
			a_context->Unmap(p.params.Get(), 0);
			return true;
		};

		constexpr float CLEAR[4]{};
		a_context->ClearRenderTargetView(target.colourRTV.Get(), CLEAR);
		a_context->ClearDepthStencilView(target.depthDSV.Get(), D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.0f, 0);
		a_context->OMSetRenderTargets(1, target.colourRTV.GetAddressOf(), target.depthDSV.Get());
		a_context->RSSetState(p.raster.Get());
		D3D11_VIEWPORT viewport{ 0.0f, 0.0f, static_cast<float>(target.width * target.supersample), static_cast<float>(target.height * target.supersample), 0.0f, 1.0f };
		a_context->RSSetViewports(1, &viewport);
		a_context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		a_context->GSSetShader(nullptr, nullptr, 0);
		a_context->HSSetShader(nullptr, nullptr, 0);
		a_context->DSSetShader(nullptr, nullptr, 0);
		a_context->VSSetConstantBuffers(0, 1, p.params.GetAddressOf());
		a_context->PSSetConstantBuffers(0, 1, p.params.GetAddressOf());
		if (!a_scene.transparent && upload(base)) {
			a_context->OMSetBlendState(p.opaque.Get(), nullptr, 0xFFFFFFFF);
			a_context->OMSetDepthStencilState(p.depthOff.Get(), 0);
			a_context->IASetInputLayout(nullptr);
			a_context->VSSetShader(p.bgVs.Get(), nullptr, 0);
			a_context->PSSetShader(p.bgPs.Get(), nullptr, 0);
			a_context->Draw(3, 0);
		}
		a_context->PSSetShader(p.ps.Get(), nullptr, 0);
		ID3D11SamplerState* const samplers[2] = { p.sampler.Get(), p.shadow.Sampler() };
		a_context->PSSetSamplers(0, 2, samplers);

		// A split shape's strong strands in the solid pass and its faint edges in the blended one, divided here
		constexpr float kSplit = 0.5f;
		constexpr UINT  TEXTURES = 11;
		const auto      drawMesh = [&](const Mesh& a_mesh, bool a_blendPass) {
            Params params = base;
            params.useTexture = a_mesh.diffuse ? 1u : 0u;
            params.useAlpha = a_mesh.useAlpha ? 1u : 0u;
            params.useTint = a_mesh.hasTint ? 1u : 0u;
            params.useFaceTint = a_mesh.faceTint ? 1u : 0u;
            params.useDetail = a_mesh.faceTint && a_mesh.detail ? 1u : 0u;
            params.useNormalMap = a_mesh.normalMap ? (a_mesh.tangentNormals ? 2u : 1u) : 0u;
            params.useGlow = a_mesh.glow ? 1u : 0u;
            params.useEnv = a_mesh.envMap && a_mesh.envScale > 0.0f ? (a_mesh.envUntinted ? 2u : 1u) : 0u;
            params.uvTransform = { a_mesh.uvTransform[0], a_mesh.uvTransform[1], a_mesh.uvTransform[2], a_mesh.uvTransform[3] };
            params.useEnvMask = a_mesh.envMask ? (a_mesh.envMaskInAlpha ? 2u : 1u) : 0u;
            params.envScale = a_mesh.envScale;
            params.alpha = a_mesh.alpha;
            params.cutoff = a_mesh.split && !a_blendPass ? std::max(a_mesh.cutoff, kSplit) : a_mesh.cutoff;
            params.ceiling = a_mesh.split && a_blendPass ? kSplit : 2.0f;
            params.tint = { a_mesh.tint[0], a_mesh.tint[1], a_mesh.tint[2] };
            params.specularStrength = a_mesh.specularStrength;
            params.specularPower = a_mesh.specularPower;
            params.emissive = { a_mesh.emissive[0], a_mesh.emissive[1], a_mesh.emissive[2] };
            params.emissiveStrength = a_mesh.emissiveStrength;
            params.twoSided = a_mesh.twoSided ? 1u : 0u;
            params.useVertexAlpha = a_mesh.vertexAlpha ? 1u : 0u;
            params.blended = a_blendPass ? 1u : 0u;
            params.useEffect = a_mesh.effect ? 1u : 0u;
            params.usePalette = a_mesh.effect && a_mesh.palette ? (a_mesh.paletteAlpha ? 2u : 1u) : 0u;
            params.useFalloff = a_mesh.effect && a_mesh.falloff ? 1u : 0u;
            params.effectColour = { a_mesh.effectColour[0], a_mesh.effectColour[1], a_mesh.effectColour[2], a_mesh.effectColour[3] };
            params.effectScale = a_mesh.effectScale;
            params.falloffData = { a_mesh.falloffData[0], a_mesh.falloffData[1], a_mesh.falloffData[2], a_mesh.falloffData[3] };
            params.useSkinTint = a_mesh.skinTint && !a_mesh.effect ? 1u : 0u;
            params.skinTint = { a_mesh.skinTintColour[0], a_mesh.skinTintColour[1], a_mesh.skinTintColour[2] };
            const bool pbr = a_mesh.truePbr && a_mesh.surface;
            const auto mask = std::ranges::find(masks, a_mesh.envMask.Get());
            const bool probed = mask != masks.end() && MayBeComplex(a_mesh);
            params.surfaceKind = a_mesh.effect ? 0u : pbr ? 1u : probed ? 2u : a_mesh.surface && !a_mesh.truePbr ? 3u : 0u;
            params.maskIndex = probed ? static_cast<std::uint32_t>(mask - masks.begin()) : 0u;
            params.roughnessScale = a_mesh.roughnessScale;
            params.specularLevel = a_mesh.specularLevel;
            if (pbr) {
                params.useEnv = 0;  // has a reflection of its own
            }
            for (int r = 0; r < 3; ++r) {
                params.turn[r] = { a_mesh.normalTurn[r * 3], a_mesh.normalTurn[r * 3 + 1], a_mesh.normalTurn[r * 3 + 2], 0.0f };
            }
            if (!upload(params)) {
                return;
            }
            a_context->RSSetState(!a_mesh.twoSided && a_mesh.windingFront ? p.rasterCullBack.Get() : p.raster.Get());

            // A caller's own vertices are the first 32 bytes of FUCK's, without the colour
            a_context->IASetInputLayout(a_mesh.plain ? p.plainLayout.Get() : p.layout.Get());
            a_context->VSSetShader(a_mesh.plain ? p.plainVs.Get() : p.vs.Get(), nullptr, 0);
            const UINT    stride = a_mesh.plain ? static_cast<UINT>(offsetof(Vertex, r)) : sizeof(Vertex), offset = 0;
            ID3D11Buffer* vb = a_mesh.vertexBuffer.Get();
            a_context->IASetVertexBuffers(0, 1, &vb, &stride, &offset);
            a_context->IASetIndexBuffer(a_mesh.indexBuffer.Get(), DXGI_FORMAT_R32_UINT, 0);
            auto* const               cube = pbr || (a_mesh.envMap && IsPlaceholder(a_mesh.envMap.Get())) ? p.studio.Get() : a_mesh.envMap.Get();
            ID3D11ShaderResourceView* srvs[TEXTURES] = { a_mesh.diffuse.Get(), a_mesh.faceTint.Get(), a_mesh.detail.Get(), a_mesh.normalMap.Get(), a_mesh.glow.Get(),
                                                  cube, a_mesh.envMask.Get(), a_mesh.palette.Get(), a_mesh.surface.Get(), shadowMap, target.masksSRV.Get() };
            a_context->PSSetShaderResources(0, TEXTURES, srvs);
            a_context->DrawIndexed(a_mesh.indexCount, 0, 0);
		};

		// Solid first, then what blends, over them
		a_context->OMSetDepthStencilState(p.depthWrite.Get(), 0);
		a_context->OMSetBlendState(p.opaque.Get(), nullptr, 0xFFFFFFFF);
		for (const auto& mesh : a_scene.meshes) {
			if (!mesh.blendAlpha || mesh.split) {
				drawMesh(mesh, false);
			}
		}
		// What blends laid on farthest first, as the game sorts it, by the middle of its bounds. One without bounds, a caller's own,
		// keeps its place in the order given
		std::vector<std::pair<float, const Mesh*>> blended;
		for (const auto& mesh : a_scene.meshes) {
			if (!mesh.blendAlpha) {
				continue;
			}
			float away = 0.0f;
			if (mesh.hasBounds) {
				const float d[3] = { (mesh.min[0] + mesh.max[0]) * 0.5f - base.eyePos.x, (mesh.min[1] + mesh.max[1]) * 0.5f - base.eyePos.y,
					                 (mesh.min[2] + mesh.max[2]) * 0.5f - base.eyePos.z };
				away = d[0] * d[0] + d[1] * d[1] + d[2] * d[2];
			}
			blended.emplace_back(away, &mesh);
		}
		if (std::ranges::all_of(blended, [](const auto& a_b) { return a_b.second->hasBounds; })) {
			std::ranges::stable_sort(blended, std::ranges::greater{}, &std::pair<float, const Mesh*>::first);
		}

		a_context->OMSetDepthStencilState(p.depthTest.Get(), 0);
		for (const auto& [away, mesh] : blended) {
			// An additive shell, as many effect shaders and an eye's glossy outer layer are, adds its light to what's behind it
			a_context->OMSetBlendState(mesh->additive ? p.additive.Get() : p.blend.Get(), nullptr, 0xFFFFFFFF);
			drawMesh(*mesh, true);
		}

		ID3D11ShaderResourceView* none[TEXTURES]{};
		a_context->PSSetShaderResources(0, TEXTURES, none);

		// Down to the finished picture, on the GPU.
		viewport.Width = static_cast<float>(target.width);
		viewport.Height = static_cast<float>(target.height);
		a_context->OMSetRenderTargets(1, target.pictureRTV.GetAddressOf(), nullptr);
		a_context->RSSetViewports(1, &viewport);
		a_context->RSSetState(p.raster.Get());
		a_context->OMSetBlendState(p.opaque.Get(), nullptr, 0xFFFFFFFF);
		a_context->OMSetDepthStencilState(p.depthOff.Get(), 0);
		a_context->IASetInputLayout(nullptr);
		a_context->VSSetShader(p.resolveVs.Get(), nullptr, 0);
		a_context->PSSetShader(p.resolvePs.Get(), nullptr, 0);
		a_context->PSSetConstantBuffers(0, 1, target.constants.GetAddressOf());
		a_context->PSSetShaderResources(0, 1, target.colourSRV.GetAddressOf());
		a_context->Draw(3, 0);
		a_context->PSSetShaderResources(0, 1, none);
		a_context->OMSetRenderTargets(0, nullptr, nullptr);
		return complete;
	}
}
