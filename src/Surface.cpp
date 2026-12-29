#include "MaskProbe.h"
#include "SurfaceState.h"

#include <algorithm>

namespace render
{
	namespace
	{
		// One plain texture: what a finished picture can be copied into and then be complete.
		[[nodiscard]] bool TakesPicture(const D3D11_TEXTURE2D_DESC& a_desc)
		{
			return a_desc.MipLevels == 1 && a_desc.ArraySize == 1 && a_desc.SampleDesc.Count == 1 && a_desc.Usage == D3D11_USAGE_DEFAULT;
		}
	}

	namespace detail
	{
		std::optional<Format> FromDXGI(DXGI_FORMAT a_format)
		{
			switch (a_format) {
			case DXGI_FORMAT_R8G8B8A8_TYPELESS:
			case DXGI_FORMAT_R8G8B8A8_UNORM:
			case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
				return Format::kRGBA8;
			case DXGI_FORMAT_B8G8R8A8_TYPELESS:
			case DXGI_FORMAT_B8G8R8A8_UNORM:
			case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
				return Format::kBGRA8;
			default:
				return std::nullopt;
			}
		}

		bool OnDevice(ID3D11DeviceChild* a_object, ID3D11DeviceChild* a_other)
		{
			ComPtr<ID3D11Device> first;
			ComPtr<ID3D11Device> second;
			a_object->GetDevice(&first);
			a_other->GetDevice(&second);
			// COM identity: overlays such as ENB hand out wrappers.
			ComPtr<IUnknown> a;
			ComPtr<IUnknown> b;
			return first && second && SUCCEEDED(first.As(&a)) && SUCCEEDED(second.As(&b)) && a.Get() == b.Get();
		}
	}

	Surface::Surface(std::unique_ptr<State> a_state) :
		state(std::move(a_state)) {}
	Surface::Surface(Surface&&) noexcept = default;
	Surface& Surface::operator=(Surface&&) noexcept = default;
	Surface::~Surface() = default;

	std::expected<Surface, std::string> Surface::Create(ID3D11Device* a_device, std::uint32_t a_width, std::uint32_t a_height, std::uint32_t a_supersample, Format a_format)
	{
		if (!a_device || !a_width || !a_height || a_width > MAX_SIZE || a_height > MAX_SIZE) {
			return std::unexpected("Surface: no device, or a size outside 1 to 4096");
		}
		auto s = std::make_unique<State>();
		s->width = a_width;
		s->height = a_height;
		s->format = a_format;
		s->supersample = std::min(std::clamp(a_supersample, 1u, 4u), MAX_SIZE / std::max(a_width, a_height));

		detail::Steps        step;
		D3D11_TEXTURE2D_DESC desc{ a_width * s->supersample, a_height * s->supersample, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, { 1, 0 }, D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE };
		step(a_device->CreateTexture2D(&desc, nullptr, &s->colour), "Surface colour");
		desc.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
		desc.BindFlags = D3D11_BIND_DEPTH_STENCIL;
		step(a_device->CreateTexture2D(&desc, nullptr, &s->depth), "Surface depth");
		desc.Width = a_width;
		desc.Height = a_height;
		desc.Format = detail::ToDXGI(a_format);
		desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
		step(a_device->CreateTexture2D(&desc, nullptr, &s->picture), "Surface picture");
		detail::ComPtr<ID3D11Texture2D> masks;
		desc.Width = detail::MaskProbe::MAX_MASKS;
		desc.Height = 1;
		desc.Format = DXGI_FORMAT_R8_UNORM;
		step(a_device->CreateTexture2D(&desc, nullptr, &masks), "Surface masks");
		if (step.Failed()) {
			return std::unexpected(step.error);
		}
		step(a_device->CreateRenderTargetView(s->colour.Get(), nullptr, &s->colourRTV), "Surface colour target");
		step(a_device->CreateShaderResourceView(s->colour.Get(), nullptr, &s->colourSRV), "Surface colour view");
		step(a_device->CreateDepthStencilView(s->depth.Get(), nullptr, &s->depthDSV), "Surface depth target");
		step(a_device->CreateRenderTargetView(s->picture.Get(), nullptr, &s->pictureRTV), "Surface picture target");
		step(a_device->CreateShaderResourceView(s->picture.Get(), nullptr, &s->pictureSRV), "Surface picture view");
		step(a_device->CreateRenderTargetView(masks.Get(), nullptr, &s->masksRTV), "Surface masks target");
		step(a_device->CreateShaderResourceView(masks.Get(), nullptr, &s->masksSRV), "Surface masks view");
		s->shadow.Create(a_device, step);
		const std::uint32_t    constants[4]{ s->supersample };
		D3D11_BUFFER_DESC      buffer{ sizeof(constants), D3D11_USAGE_IMMUTABLE, D3D11_BIND_CONSTANT_BUFFER };
		D3D11_SUBRESOURCE_DATA data{ constants };
		step(a_device->CreateBuffer(&buffer, &data, &s->constants), "Surface constants");
		if (step.Failed()) {
			return std::unexpected(step.error);
		}
		return Surface(std::move(s));
	}

	std::expected<Surface, std::string> Surface::CreateFor(ID3D11Texture2D* a_texture, std::uint32_t a_supersample)
	{
		if (!a_texture) {
			return std::unexpected("Surface: no texture");
		}
		D3D11_TEXTURE2D_DESC desc{};
		a_texture->GetDesc(&desc);
		const auto format = detail::FromDXGI(desc.Format);
		if (!format) {
			return std::unexpected("Surface: the texture is not 8-bit RGBA or BGRA");
		}
		if (!TakesPicture(desc)) {
			return std::unexpected("Surface: the texture has mips, slices or samples, or is not of default usage");
		}
		detail::ComPtr<ID3D11Device> device;
		a_texture->GetDevice(&device);
		return Create(device.Get(), desc.Width, desc.Height, a_supersample, *format);
	}

	ID3D11Texture2D*          Surface::Texture() const { return state->picture.Get(); }
	ID3D11ShaderResourceView* Surface::View() const { return state->pictureSRV.Get(); }
	std::uint32_t             Surface::Width() const { return state->width; }
	std::uint32_t             Surface::Height() const { return state->height; }
	Format                    Surface::ColourFormat() const { return state->format; }

	bool Surface::CopyTo(ID3D11DeviceContext* a_context, ID3D11Texture2D* a_destination) const
	{
		if (!a_context || !a_destination) {
			return false;
		}
		D3D11_TEXTURE2D_DESC desc{};
		a_destination->GetDesc(&desc);
		if (desc.Width != state->width || desc.Height != state->height || !TakesPicture(desc) ||
		    detail::FromDXGI(desc.Format) != state->format || !detail::OnDevice(a_destination, state->picture.Get())) {
			return false;
		}
		a_context->CopySubresourceRegion(a_destination, 0, 0, 0, 0, state->picture.Get(), 0, nullptr);
		return true;
	}
}
