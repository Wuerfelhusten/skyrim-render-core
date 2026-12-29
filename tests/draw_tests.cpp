// What Draw() makes of a scene, where a comparison with FUCK can't tell.
#include "Rig.h"
#include "Scenes.h"

#include <array>
#include <limits>

namespace
{
	using scenes::Ball;
	using scenes::Upload;
	using scenes::White;

	render::Material Unlit(float a_red, float a_green, float a_blue)
	{
		render::Material look;
		look.effect = true;
		look.effectColour = { a_red, a_green, a_blue, 1.0f };
		return look;
	}

	void TestPlain(const Rig& a_rig)
	{
		const auto ball = White(Ball(10));
		const auto full = Upload(a_rig.d3d, ball), plain = scenes::UploadPlain(a_rig.d3d, ball);
		Check(Difference(a_rig.Shot(Front({ &full, 1 })), a_rig.Shot(Front({ &plain, 1 }))) == 0, "vertices without a colour draw as white ones");
	}

	void TestHairTint(const Rig& a_rig)
	{
		const auto shot = [&](int a_texture, float a_tint) {
			render::Material hair;
			hair.diffuse = scenes::Texture(a_rig.d3d, [&](int, int, int) { return scenes::Byte(a_texture, a_texture, a_texture, 255); });
			hair.hasTint = true;
			hair.tint = { a_tint, a_tint, a_tint };
			const auto ball = Upload(a_rig.d3d, White(Ball(10)), hair);
			return a_rig.Shot(Front({ &ball, 1 }));
		};
		Check(Difference(shot(10, 16.0f), shot(160, 1.0f)) <= 1, "a tint past 1 brings a dark hair texture back up");
	}

	void TestLight(const Rig& a_rig)
	{
		const auto ball = Upload(a_rig.d3d, Ball(10));
		auto       scene = Front({ &ball, 1 });
		const auto lit = a_rig.Shot(scene);
		scene.light.ambient = 0.0f;
		Check(Difference(lit, a_rig.Shot(scene)) > 20, "ambient light counts");
	}

	void TestRollOff(const Rig& a_rig)
	{
		const auto shell = Upload(a_rig.d3d, White(Ball(10)), Unlit(0.95f, 0.95f, 0.95f)), ball = Upload(a_rig.d3d, Ball(10));
		auto       flat = Front({ &shell, 1 }), lit = Front({ &ball, 1 });
		lit.grade.exposure = 2.5f;
		const auto rolled = a_rig.Shot(lit);
		// 0.8 + 0.2 * (1 - exp(-(0.95 - 0.8) / 0.2))
		Check(std::abs(Centre(a_rig.Shot(flat), kRed) - 231) <= 1, "a bright shell is rolled off");
		flat.grade.rollOff = lit.grade.rollOff = false;
		Check(Centre(a_rig.Shot(flat), kRed) == 242, "without the roll-off a colour is exact");
		Check(Difference(rolled, a_rig.Shot(lit)) > 10, "the roll-off can be turned off for lit shapes too");
	}

	void TestGrade(const Rig& a_rig)
	{
		const auto ball = Upload(a_rig.d3d, Ball(10));
		const auto shot = [&](const render::Grade& a_grade) {
			auto scene = Front({ &ball, 1 });
			scene.grade = a_grade;
			return a_rig.Shot(scene);
		};
		struct Range
		{
			float render::Grade::* field;
			float                  min;
			float                  max;
		};
		const auto neutral = shot({});
		for (const auto& [field, min, max] : { Range{ &render::Grade::exposure, 0.25f, 4.0f }, Range{ &render::Grade::saturation, 0.0f, 3.0f }, Range{ &render::Grade::contrast, 0.25f, 3.0f } }) {
			const auto with = [&](float a_value) {
				render::Grade grade;
				grade.*field = a_value;
				return shot(grade);
			};
			Check(Difference(with(std::numeric_limits<float>::quiet_NaN()), neutral) == 0 && Difference(with(std::numeric_limits<float>::infinity()), neutral) == 0, "a grade that is not finite counts as 1");
			const auto low = with(min), high = with(max);
			Check(Difference(low, neutral) > 5 && Difference(high, neutral) > 5, "a grade counts");
			Check(Difference(with(min - 1.0f), low) == 0 && Difference(with(max + 1.0f), high) == 0, "a grade past its range is clamped");
			Check(Difference(with(min + 0.1f), low) > 0 && Difference(with(max - 0.5f), high) > 0, "a grade within its range is not");
		}
	}

	void TestCulling(const Rig& a_rig)
	{
		auto ball = Ball(10), against = ball;
		for (std::size_t i = 0; i < against.indices.size(); i += 3) {
			std::swap(against.indices[i], against.indices[i + 1]);
		}
		render::Material look;
		look.twoSided = false;
		const auto with = Upload(a_rig.d3d, ball, look), without = Upload(a_rig.d3d, against, look);
		Check(Difference(a_rig.Shot(Front({ &with, 1 })), a_rig.Shot(Front({ &without, 1 }))) <= 1, "a one-sided shape wound against its normals keeps its front");
	}

	void TestOrder(const Rig& a_rig)
	{
		auto red = Unlit(1, 0, 0), green = Unlit(0, 1, 0);
		// The same place twice.
		const std::array solid{ Upload(a_rig.d3d, White(Ball(4)), red), Upload(a_rig.d3d, White(Ball(4)), green) };
		Check(Centre(a_rig.Shot(Front(solid)), kGreen) > 200, "at the same depth the later one wins");

		red.blendAlpha = green.blendAlpha = true;
		std::vector blended{ Upload(a_rig.d3d, White(Ball(4, { 0, 6, 0 })), red), Upload(a_rig.d3d, White(Ball(4, { 0, -6, 0 })), green) };
		Check(Centre(a_rig.Shot(Front(blended)), kRed) > 200, "blended meshes are sorted: the near one is on top");
		blended[0].hasBounds = false;
		Check(Centre(a_rig.Shot(Front(blended)), kGreen) > 200, "one without bounds keeps them in the given order");
	}

	void TestMips(const Rig& a_rig)
	{
		constexpr UINT                      SIZE = 64;
		const std::vector<std::uint32_t>    red(SIZE * SIZE, 0xFF0000FF), green(SIZE * SIZE / 4, 0xFF00FF00);
		std::vector<D3D11_SUBRESOURCE_DATA> levels{ { red.data(), SIZE * 4, 0 } };
		for (UINT size = SIZE / 2; size; size /= 2) {
			levels.push_back({ green.data(), size * 4, 0 });
		}
		const D3D11_TEXTURE2D_DESC desc{ SIZE, SIZE, static_cast<UINT>(levels.size()), 1, DXGI_FORMAT_R8G8B8A8_UNORM, { 1, 0 }, D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE };
		ComPtr<ID3D11Texture2D>    texture;
		auto                       look = Unlit(1, 1, 1);
		look.uvTransform = { 0.0f, 0.0f, 8.0f, 8.0f };
		Require(SUCCEEDED(a_rig.d3d->CreateTexture2D(&desc, levels.data(), &texture)) && SUCCEEDED(a_rig.d3d->CreateShaderResourceView(texture.Get(), nullptr, look.diffuse.Put())), "texture with mips");
		const auto ball = Upload(a_rig.d3d, White(Ball(10)), look);
		Check(Centre(a_rig.Shot(Front({ &ball, 1 })), kGreen) > 200, "a texture drawn small uses its mips");
	}

	void TestNearPlane(const Rig& a_rig)
	{
		// The camera is about 70 away and the near plane 35.
		const auto ball = Upload(a_rig.d3d, Ball(1, { 0, 45, 0 }));
		Check(Covered(a_rig.Shot(Front({ &ball, 1 }))) == 0, "nothing is drawn in front of the near plane");
	}

	void TestShadow(const Rig& a_rig)
	{
		// The small ball is between the large one and the light, and out of the picture's middle.
		std::vector<render::Mesh> balls{ Upload(a_rig.d3d, White(Ball(8))), Upload(a_rig.d3d, White(Ball(3, { 0, 9, 9 }))) };
		auto                      scene = Front(balls);
		scene.light.direction = { 0.0f, 0.7f, 0.7f };
		const auto open = a_rig.Shot(scene);
		scene.light.shadow = 1.0f;
		Check(Difference(open, a_rig.Shot(scene)) > 20, "a shape in front of the light casts a shadow");
		for (auto& ball : balls) {
			ball.hasBounds = false;
		}
		Check(Difference(open, a_rig.Shot(scene)) == 0, "no shadow without bounds");
	}

	void TestSurfaces(const Rig& a_rig)
	{
		const auto flat = [&](int a_r, int a_g, int a_b, int a_a, bool a_cube = false) { return scenes::Texture(a_rig.d3d, [=](int, int, int) { return scenes::Byte(a_r, a_g, a_b, a_a); }, a_cube); };
		const auto shot = [&](const render::Material& a_look) {
			const auto ball = Upload(a_rig.d3d, White(Ball(10)), a_look);
			return a_rig.Shot(Front({ &ball, 1 }));
		};
		render::Material look;
		look.diffuse = flat(200, 120, 40, 255);
		look.envMap = flat(120, 120, 120, 255, true);
		look.envScale = 1.0f;
		look.envMask = flat(255, 128, 200, 128);
		const auto complex = shot(look);
		look.envMask = flat(255, 128, 200, 255);
		Check(Difference(complex, shot(look)) > 5, "a coloured mask with an alpha is a complex material's");
		look.envMask = flat(200, 200, 200, 128);
		const auto grey = shot(look);
		look.envMask = flat(200, 200, 200, 255);
		Check(Difference(grey, shot(look)) == 0, "a grey mask is a plain one, whatever its alpha");

		look.envMap = nullptr;
		look.envMask = nullptr;
		look.surface = flat(80, 0, 255, 255);
		look.truePbr = true;
		const auto plastic = shot(look);
		look.surface = flat(80, 255, 255, 255);
		Check(Difference(plastic, shot(look)) > 20, "True PBR tells metal from the rest");
	}

	void TestLeavesNothingBound(const Rig& a_rig)
	{
		render::Material look;
		// Slots above the first, which the last pass uses itself.
		look.diffuse = look.normalMap = look.glow = scenes::Texture(a_rig.d3d, [](int, int, int) { return scenes::Byte(100, 120, 140); });
		const auto ball = Upload(a_rig.d3d, Ball(10), look);
		(void)a_rig.Shot(Front({ &ball, 1 }));
		ID3D11ShaderResourceView*      views[11]{};
		ComPtr<ID3D11RenderTargetView> target;
		a_rig.context->PSGetShaderResources(0, 11, views);
		a_rig.context->OMGetRenderTargets(1, &target, nullptr);
		Check(std::ranges::all_of(views, [](const auto* a_view) { return !a_view; }), "no texture stays bound");
		Check(!target, "no target stays bound");
	}
}

int main()
{
	const auto rig = Rig::Software();
	TestPlain(rig);
	TestHairTint(rig);
	TestLight(rig);
	TestRollOff(rig);
	TestGrade(rig);
	TestCulling(rig);
	TestOrder(rig);
	TestMips(rig);
	TestNearPlane(rig);
	TestShadow(rig);
	TestSurfaces(rig);
	TestLeavesNothingBound(rig);
	return Finish("draw");
}
