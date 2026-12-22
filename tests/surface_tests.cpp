// Sizes, supersampling and copying into textures somebody else made.
#include "Rig.h"
#include "Scenes.h"

namespace
{
	ComPtr<ID3D11Texture2D> Texture(ID3D11Device* a_device, const D3D11_TEXTURE2D_DESC& a_desc)
	{
		ComPtr<ID3D11Texture2D> texture;
		Require(SUCCEEDED(a_device->CreateTexture2D(&a_desc, nullptr, &texture)), "foreign texture");
		return texture;
	}

	D3D11_TEXTURE2D_DESC Describe(UINT a_width, UINT a_height, DXGI_FORMAT a_format = DXGI_FORMAT_R8G8B8A8_UNORM)
	{
		return { a_width, a_height, 1, 1, a_format, { 1, 0 }, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE };
	}

	D3D11_TEXTURE2D_DESC Staging(D3D11_TEXTURE2D_DESC a_desc)
	{
		a_desc.Usage = D3D11_USAGE_STAGING;
		a_desc.BindFlags = 0;
		a_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
		return a_desc;
	}

	void TestSizes(const Rig& a_rig)
	{
		Check(!render::Surface::Create(a_rig.d3d, 4097, 16) && !render::Surface::Create(a_rig.d3d, 16, 4097) && !render::Surface::Create(a_rig.d3d, 0, 16) && !render::Surface::Create(nullptr, 16, 16), "impossible surfaces are refused");

		const auto ball = scenes::Upload(a_rig.d3d, scenes::Ball(10));
		const auto same = [&](std::uint32_t a_width, std::uint32_t a_height, std::uint32_t a_asked, std::uint32_t a_given) {
			const auto scene = Front({ &ball, 1 }, static_cast<float>(a_width) / static_cast<float>(a_height));
			return Difference(a_rig.Shot(scene, a_width, a_height, a_asked), a_rig.Shot(scene, a_width, a_height, a_given)) == 0;
		};
		Check(same(64, 64, 9, 4), "supersampling is at most 4");
		Check(same(64, 64, 0, 1), "supersampling is at least 1");
		Check(!same(64, 64, 4, 2), "supersampling shows");
		// 2048 x 4 would be a legal texture, but is past what a surface may take.
		Check(same(2048, 16, 4, 2) && same(16, 2048, 4, 2), "supersampling is lowered to fit the longer side");
	}

	void TestCopyTo(const Rig& a_rig)
	{
		const auto ball = scenes::Upload(a_rig.d3d, scenes::Ball(10));
		auto       surface = render::Surface::Create(a_rig.d3d, 64, 64).value();
		Require(a_rig.renderer->Draw(a_rig.context, Front({ &ball, 1 }), surface), "draw");
		const auto takes = [&](const D3D11_TEXTURE2D_DESC& a_desc) { return surface.CopyTo(a_rig.context, Texture(a_rig.d3d, a_desc).Get()); };
		const auto fits = [&](const D3D11_TEXTURE2D_DESC& a_desc) { return render::Surface::CreateFor(Texture(a_rig.d3d, a_desc).Get()).has_value(); };

		Check(takes(Describe(64, 64)), "a texture like the picture");
		Check(!takes(Describe(65, 64)) && !takes(Describe(64, 65)), "another size is refused");
		Check(!takes(Describe(64, 64, DXGI_FORMAT_B8G8R8A8_UNORM)), "another channel order is refused");
		Check(!surface.CopyTo(a_rig.context, nullptr) && !surface.CopyTo(nullptr, Texture(a_rig.d3d, Describe(64, 64)).Get()), "nothing to copy into, or with");
		const auto other = render::PrivateDevice::Create(true).value();
		Check(!surface.CopyTo(a_rig.context, Texture(other.device.Get(), Describe(64, 64)).Get()), "another device is refused");

		auto samples = Describe(64, 64), mips = samples, slices = samples;
		samples.SampleDesc.Count = 4;
		mips.MipLevels = 0;
		slices.ArraySize = 3;
		for (const auto& [desc, name] : { std::pair{ samples, "samples" }, std::pair{ mips, "mips" }, std::pair{ slices, "slices" }, std::pair{ Staging(Describe(64, 64)), "staging" } }) {
			Check(!takes(desc) && !fits(desc), std::string("refused by CopyTo() and CreateFor(): ") + name);
		}
		Check(fits(Describe(8, 8, DXGI_FORMAT_R8G8B8A8_TYPELESS)) && fits(Describe(8, 8, DXGI_FORMAT_B8G8R8A8_TYPELESS)), "typeless textures are fine");
		Check(!fits(Describe(8, 8, DXGI_FORMAT_R16G16B16A16_FLOAT)) && !render::Surface::CreateFor(nullptr), "other formats are not");
	}

	// As Scaleform's: BGRA, and not square.
	void TestForeignTexture(const Rig& a_rig)
	{
		constexpr UINT WIDTH = 96, HEIGHT = 64;
		const auto     ball = scenes::Upload(a_rig.d3d, scenes::Ball(10));
		const auto     scene = Front({ &ball, 1 }, 1.5f);
		const auto     expected = a_rig.Shot(scene, WIDTH, HEIGHT, 2);

		const auto desc = Describe(WIDTH, HEIGHT, DXGI_FORMAT_B8G8R8A8_UNORM_SRGB);
		const auto foreign = Texture(a_rig.d3d, desc);
		auto       surface = render::Surface::CreateFor(foreign.Get());
		Require(surface.has_value() && surface->ColourFormat() == render::Format::kBGRA8, "surface for a foreign texture");
		Check(a_rig.renderer->Draw(a_rig.context, scene, *surface) && surface->CopyTo(a_rig.context, foreign.Get()), "copy into a foreign texture");
		Check(Difference(expected, a_rig.Read(*surface)) == 0, "BGRA reads back as the same RGBA");

		const auto staging = Texture(a_rig.d3d, Staging(desc));
		a_rig.context->CopyResource(staging.Get(), foreign.Get());
		D3D11_MAPPED_SUBRESOURCE mapped{};
		Require(SUCCEEDED(a_rig.context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)), "map");
		const auto* pixel = static_cast<const std::uint8_t*>(mapped.pData) + HEIGHT / 2 * mapped.RowPitch + WIDTH / 2 * 4;
		Check(Centre(expected, kAlpha) && pixel[0] == Centre(expected, kBlue) && pixel[1] == Centre(expected, kGreen) && pixel[2] == Centre(expected, kRed) && pixel[3] == Centre(expected, kAlpha),
		      "the foreign texture holds the picture");
		a_rig.context->Unmap(staging.Get(), 0);
	}
}

int main()
{
	const auto rig = Rig::Software();
	TestSizes(rig);
	TestCopyTo(rig);
	TestForeignTexture(rig);
	return Finish("surface");
}
