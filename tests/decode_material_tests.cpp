// Every rule of the two looks, by the values FUCK's ReadMaterial and ReadMeshMaterial give.
#include "Scenes.h"

#include "render/Decode.h"
#include "render/Device.h"

#include <limits>

namespace
{
	using render::Look;
	using render::Material;
	using render::RawMaterial;

	constexpr float         NOT_A_NUMBER = std::numeric_limits<float>::quiet_NaN();
	constexpr std::uint16_t BLENDING = 1, TESTING = 1 << 9;
	constexpr std::uint16_t Modes(int a_source, int a_destination) { return static_cast<std::uint16_t>(a_source << 1 | a_destination << 5); }
	constexpr std::uint16_t PLAIN = BLENDING | Modes(6, 7), ADDING = BLENDING | Modes(6, 0), ODD = BLENDING | Modes(4, 1);

	RawMaterial Lighting(std::int32_t a_feature = 0, std::uint64_t a_flags = 0)
	{
		RawMaterial raw;
		raw.kind = RawMaterial::Kind::kLighting;
		raw.feature = a_feature;
		raw.flags = a_flags;
		return raw;
	}

	RawMaterial Alpha(std::uint16_t a_flags, std::uint8_t a_threshold = 0, float a_alpha = 1.0f)
	{
		auto raw = Lighting();
		raw.hasAlphaProperty = true;
		raw.alphaFlags = a_flags;
		raw.alphaThreshold = a_threshold;
		raw.materialAlpha = a_alpha;
		return raw;
	}

	Material Portrait(const RawMaterial& a_raw) { return render::DecodeMaterial(a_raw, Look::kPortrait).value(); }
	Material Item(const RawMaterial& a_raw) { return render::DecodeMaterial(a_raw, Look::kItem).value(); }
	bool     Near(float a_a, float a_b) { return std::abs(a_a - a_b) < 1e-5f; }

	struct Fading
	{
		bool  useAlpha, blendAlpha, split, additive;
		float cutoff;
	};
	bool Fades(const Material& a_material, const Fading& a_expected)
	{
		return a_material.useAlpha == a_expected.useAlpha && a_material.blendAlpha == a_expected.blendAlpha && a_material.split == a_expected.split &&
		       a_material.additive == a_expected.additive && Near(a_material.cutoff, a_expected.cutoff);
	}

	void Shared()
	{
		for (const auto look : { Look::kPortrait, Look::kItem }) {
			const auto read = [&](const RawMaterial& a_raw) { return render::DecodeMaterial(a_raw, look).value(); };
			auto       raw = Lighting();
			raw.uvOffset = { 0.5f, NOT_A_NUMBER };
			raw.uvScale = { 2.0f, 5000.0f };
			Check(read(raw).uvTransform == std::array{ 0.5f, 0.0f, 2.0f, 1024.0f }, "uv transform, clamped");
			raw.uvScale = { 2.0f, 0.0f };
			Check(read(raw).uvTransform == std::array{ 0.0f, 0.0f, 1.0f, 1.0f }, "a uv scale of zero is no transform");
			raw.propertyAlpha = 0.5f;
			raw.materialAlpha = 0.5f;
			Check(Near(read(raw).alpha, 0.25f), "both alphas");
			raw.propertyAlpha = NOT_A_NUMBER;
			raw.materialAlpha = 7.0f;
			Check(read(raw).alpha == 1.0f, "alpha clamped, NaN is opaque");
			Check(!read(Lighting()).twoSided && read(Lighting(0, RawMaterial::kTwoSided)).twoSided, "two-sided by flag");
			Check(read(Lighting(0, RawMaterial::kVertexAlpha)).vertexAlpha, "vertex alpha by flag");

			raw = Lighting(RawMaterial::kHairTint);
			raw.tint = { 0.2f, NOT_A_NUMBER, 3.0f };
			Check(read(raw).hasTint && !read(raw).skinTint && read(raw).tint == std::array{ 0.2f, 1.0f, 3.0f }, "hair tint, past 1");
			raw.tint[2] = 500.0f;
			Check(read(raw).tint[2] == 128.0f, "hair tint, clamped");
			raw.feature = RawMaterial::kFaceGenRGBTint;
			Check(read(raw).skinTint && !read(raw).hasTint && read(raw).skinTintColour == std::array{ 0.2f, 1.0f, 1.0f }, "skin tint");
			Check(!render::DecodeMaterial({}, look), "neither shader");
		}
	}

	void Textures(ID3D11Device* a_device)
	{
		const auto view = [&] { return render::RawTexture{ scenes::Texture(a_device, [](int, int, int) { return scenes::Byte(1, 2, 3); }), "textures\\a.dds" }; };
		for (const auto look : { Look::kPortrait, Look::kItem }) {
			const auto read = [&](const RawMaterial& a_raw) { return render::DecodeMaterial(a_raw, look).value(); };
			auto       raw = Lighting(RawMaterial::kEnvironmentMap);
			raw.diffuse = view();
			raw.normal = view();
			raw.envMap = view();
			raw.envScale = 9.0f;
			auto out = read(raw);
			Check(out.diffuse.Get() == raw.diffuse.view.Get() && out.normalMap.Get() == raw.normal.view.Get() && out.tangentNormals, "diffuse and tangent space normals");
			Check(out.envMap && out.envMask.Get() == raw.normal.view.Get() && out.envMaskInAlpha && !out.envUntinted && out.envScale == 4.0f, "no mask: the normal map's alpha");
			raw.envMask = view();
			raw.envMask.path = "textures\\actors\\character\\EyeS\\m.dds";
			out = read(raw);
			Check(out.envMask.Get() == raw.envMask.view.Get() && !out.envMaskInAlpha && out.envUntinted, "own mask, and an eye by its name");
			raw.feature = RawMaterial::kEye;
			raw.envMask = {};
			out = read(raw);
			Check(out.envMap && !out.envMask && !out.envMaskInAlpha && out.envUntinted, "an eye takes no mask from the normal map");
			raw.flags = RawMaterial::kModelSpaceNormals;
			Check(read(raw).normalMap && !read(raw).tangentNormals, "model space normals");

			raw = Lighting(RawMaterial::kGlowMap, RawMaterial::kHasGlowMap);
			raw.glow = view();
			raw.emissiveScale = 1.5f;
			Check(!read(raw).glow, "no emissive colour, no glow");
			raw.emissive = { 1.0f, 0.5f, NOT_A_NUMBER };
			Check(read(raw).glow && read(raw).emissiveStrength == 1.5f && read(raw).emissive == std::array{ 1.0f, 0.5f, 0.0f }, "a glow map at full strength");
		}
		auto pbr = Lighting();
		pbr.surface = view();
		pbr.roughnessScale = 0.5f;
		Check(Item(pbr).surface && !Item(pbr).truePbr && Item(pbr).roughnessScale == 1.0f, "a surface without True PBR is skin's shine");
		pbr.truePbr = true;
		Check(Item(pbr).truePbr && Portrait(pbr).truePbr && Item(pbr).roughnessScale == 0.5f, "True PBR");
		pbr.surface = {};
		Check(!Item(pbr).truePbr, "no True PBR without its texture");
		auto face = Lighting(RawMaterial::kFaceGen);
		face.faceTint = view();
		face.detail = view();
		Check(Portrait(face).faceGen && Portrait(face).faceTint && Portrait(face).detail, "portrait: face tint and detail");
		Check(!Item(face).faceGen && !Item(face).faceTint && !Item(face).detail, "item: no face");
	}

	void Shine()
	{
		auto raw = Lighting(0, RawMaterial::kSpecular);
		raw.specularScale = 1.0f;
		raw.specularPower = 200.0f;
		Check(Near(Item(raw).specularStrength, 0.095f) && Item(raw).specularPower == 96.0f, "item: shine from the material");
		raw.specularScale = 100.0f;
		raw.specularPower = NOT_A_NUMBER;
		Check(Near(Item(raw).specularStrength, 0.1775f) && Item(raw).specularPower == 42.0f, "item: shine clamped");
		Check(Near(Item(Lighting()).specularStrength, 0.045f), "item: no specular flag");
		Check(Portrait(raw).specularStrength == 0.10f && Portrait(raw).specularPower == 42.0f, "portrait: always the same shine");

		raw = Lighting();
		raw.emissive = { 1.0f, 1.0f, 1.0f };
		raw.emissiveScale = 1.0f;
		Check(Near(Item(raw).emissiveStrength, 0.12f) && Item(raw).emissive[0] == 1.0f, "item: faint self light");
		raw.emissiveScale = 50.0f;
		Check(Near(Item(raw).emissiveStrength, 0.32f), "item: self light at most 0.32");
		Check(Portrait(raw).emissiveStrength == 0.0f && Portrait(raw).emissive[0] == 0.0f, "portrait: none without a glow map");
		raw.emissiveScale = 0.0f;
		Check(Item(raw).emissive[0] == 0.0f, "no emission");
		raw.flags = RawMaterial::kOwnEmit;
		Check(Item(raw).emissive[0] == 1.0f, "emission by flag");
	}

	void Transparency()
	{
		Check(Fades(Portrait(Lighting()), { false, false, false, false, 0.0f }) && Fades(Item(Lighting()), { false, false, false, false, 0.0f }), "opaque");
		for (const auto flag : { RawMaterial::kScreendoorAlphaFade, RawMaterial::kPremultAlpha, RawMaterial::kVertexAlpha }) {
			Check(Fades(Portrait(Lighting(0, flag)), { false, false, false, false, 0.0f }), "portrait: a flag alone doesn't blend");
			Check(Fades(Item(Lighting(0, flag)), { true, true, false, false, 0.0f }), "item: fades by flag");
		}
		auto faint = Lighting();
		faint.materialAlpha = 0.9f;
		Check(Fades(Portrait(faint), { true, true, false, false, 0.0f }) && Fades(Item(faint), { true, true, false, false, 0.0f }), "faint without an alpha property");
		const auto both = [](const RawMaterial& a_raw, const Fading& a_portrait, const Fading& a_item, std::string_view a_name) {
			Check(Fades(Portrait(a_raw), a_portrait), std::string("portrait: ").append(a_name));
			Check(Fades(Item(a_raw), a_item), std::string("item: ").append(a_name));
		};
		both(Alpha(0), { false, false, false, false, 0.005f }, { false, false, false, false, 0.0f }, "an alpha property that does nothing");
		both(Alpha(PLAIN), { true, true, false, false, 0.005f }, { true, true, false, false, 0.005f }, "blended");
		both(Alpha(ODD), { true, true, false, false, 0.005f }, { true, true, false, false, 0.005f }, "blended in another way");
		both(Alpha(TESTING, 51), { true, false, false, false, 0.2f }, { true, false, false, false, 0.2f }, "cut");
		both(Alpha(TESTING, 0), { true, false, false, false, 0.005f }, { true, false, false, false, 0.04f }, "cut at 0");
		both(Alpha(TESTING, 255), { true, false, false, false, 0.95f }, { true, false, false, false, 0.95f }, "cut at 255");
		both(Alpha(PLAIN | TESTING, 51), { true, true, true, false, 0.2f }, { true, true, false, false, 0.2f }, "blended and cut");
		both(Alpha(ODD | TESTING, 51), { true, true, true, false, 0.2f }, { true, false, false, false, 0.2f }, "blended in another way and cut");
		both(Alpha(ADDING), { true, true, false, true, 0.005f }, { true, true, false, true, 0.005f }, "added");
		both(Alpha(ADDING | TESTING, 51), { true, true, true, false, 0.2f }, { true, false, false, false, 0.2f }, "added and cut");
		both(Alpha(ADDING | TESTING, 51, 0.5f), { true, true, true, true, 0.2f }, { true, true, false, true, 0.2f }, "added, cut and faint");
	}

	void Effects(ID3D11Device* a_device)
	{
		RawMaterial raw;
		raw.kind = RawMaterial::Kind::kEffect;
		raw.effectColour = { 0.5f, 2.0f, NOT_A_NUMBER, 0.25f };
		raw.effectScale = 20.0f;
		raw.propertyAlpha = 0.5f;
		raw.materialAlpha = 0.1f;
		raw.falloff = { NOT_A_NUMBER, NOT_A_NUMBER, 0.5f, -1.0f };
		raw.palette.view = scenes::Texture(a_device, [](int, int, int) { return scenes::Byte(1, 2, 3); });
		for (const auto look : { Look::kPortrait, Look::kItem }) {
			raw.flags = 0;
			raw.hasAlphaProperty = false;
			auto out = render::DecodeMaterial(raw, look).value();
			Check(out.effect && out.effectColour == std::array{ 0.5f, 1.0f, 1.0f, 0.25f } && out.effectScale == 8.0f && out.alpha == 0.5f, "effect colours");
			Check(Fades(out, { true, true, false, false, 0.003f }) && out.vertexAlpha && !out.twoSided && !out.palette && !out.falloff, "an effect always blends");
			raw.flags = RawMaterial::kPaletteColour | RawMaterial::kPaletteAlpha | RawMaterial::kFalloff | RawMaterial::kTwoSided;
			raw.hasAlphaProperty = true;
			raw.alphaFlags = ADDING | TESTING;
			out = render::DecodeMaterial(raw, look).value();
			Check(out.palette && out.paletteAlpha && out.twoSided && out.falloff && out.falloffData == std::array{ 1.0f, 0.0f, 0.5f, 0.0f }, "palette and falloff");
			Check(Fades(out, { true, true, false, true, 0.003f }), "an added effect");
			raw.flags = RawMaterial::kPaletteAlpha;
			Check(!render::DecodeMaterial(raw, look)->paletteAlpha, "palette alpha needs the palette");
		}
	}

	// What Decode() itself makes of a look.
	void Shapes(ID3D11Device* a_device)
	{
		render::RawShape shape;
		shape.vertexCount = 3;
		auto& buffer = shape.buffers.emplace_back((3ull << 44) | 5 | 4ull << 8);  // position and uv
		buffer.bytes.resize(3 * 20);
		const std::array positions{ 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f };
		for (std::size_t i = 0; i < 3; ++i) {
			std::memcpy(buffer.bytes.data() + i * 20, positions.data() + i * 3, 12);
		}
		auto& partition = shape.partitions.emplace_back();
		partition.buffer = 0, partition.triangles = 1, partition.indices = { 0, 1, 2 };

		shape.material = Alpha(PLAIN);
		shape.material.diffuse.path = "textures\\a.dds";
		const auto refused = render::Decode(shape);
		Check(!refused && refused.error().texturesPending, "portrait: a see-through shape without its texture is left out, to be tried again");
		shape.material.diffuse.path.clear();
		const auto never = render::Decode(shape);
		Check(!never && !never.error().texturesPending, "portrait: there is no texture to wait for");
		shape.material.diffuse.path = "textures\\a.dds";
		const auto item = render::Decode(shape, { .look = Look::kItem });
		Check(item && item->texturesPending && !item->geometry.windingFront, "item: it is kept, and says that a texture is missing");
		shape.material.diffuse.view = scenes::Texture(a_device, [](int, int, int) { return scenes::Byte(1, 2, 3); });
		const auto ready = render::Decode(shape);
		Check(ready && !ready->texturesPending, "all textures there");

		// A texture this look doesn't draw is nothing to wait for.
		const auto pending = [&](Look a_look) { return render::Decode(shape, { .look = a_look })->texturesPending; };
		shape.material = Lighting(RawMaterial::kFaceGen);
		shape.material.faceTint.path = "textures\\tint.dds";
		Check(pending(Look::kPortrait) && !pending(Look::kItem), "a face tint counts for the portrait only");
		shape.material = Lighting(RawMaterial::kGlowMap);
		shape.material.glow.path = "textures\\glow.dds";
		Check(!pending(Look::kPortrait), "a glow texture that isn't lit");
		shape.material.emissive = { 1.0f, 1.0f, 1.0f };
		shape.material.emissiveScale = 1.0f;
		Check(pending(Look::kPortrait), "a glow texture that is");
		shape.material = {};
		shape.material.kind = RawMaterial::Kind::kEffect;
		shape.material.palette.path = "textures\\palette.dds";
		Check(!pending(Look::kPortrait), "a palette the effect doesn't use");
		shape.material.flags = RawMaterial::kPaletteColour;
		Check(pending(Look::kPortrait), "a palette it uses");

		// Drawn with a texture of another device it would be wrong or crash.
		const auto other = render::PrivateDevice::Create(true);
		Require(other.has_value(), "second software device");
		shape.material = Lighting(0);
		shape.material.diffuse.view = scenes::Texture(a_device, [](int, int, int) { return scenes::Byte(1, 2, 3); });
		const auto decoded = render::Decode(shape);
		Check(decoded && render::Upload(a_device, *decoded) && !render::Upload(other->device.Get(), *decoded), "a texture of another device is refused");

		shape.material = Lighting(RawMaterial::kFaceGenRGBTint);
		shape.faceBranch = true;
		Check(!render::Decode(shape)->material.faceGen && render::Decode(shape, { .skinCountsAsFace = true })->material.faceGen, "skin below the face, by option");
		shape.faceBranch = false;
		Check(!render::Decode(shape, { .skinCountsAsFace = true })->material.faceGen, "skin elsewhere is no face");
	}
}

int main()
{
	auto device = render::PrivateDevice::Create(true);
	Require(device.has_value(), "software device");
	Shared();
	Textures(device->device.Get());
	Shine();
	Transparency();
	Effects(device->device.Get());
	Shapes(device->device.Get());
	std::cout << (failures ? "decode material tests failed\n" : "decode material tests passed\n");
	return failures ? 1 : 0;
}
