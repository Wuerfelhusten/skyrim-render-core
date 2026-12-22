#pragma once
#include "render/Camera.h"
#include "render/Mesh.h"
#include "render/Ref.h"

#include <cstdint>
#include <expected>
#include <memory>
#include <span>
#include <string>

struct ID3D11Device;
struct ID3D11DeviceContext;
struct ID3D11ShaderResourceView;
struct ID3D11Texture2D;

namespace render
{
	enum class Format : std::uint8_t
	{
		kRGBA8,
		kBGRA8,
	};

	// What a picture is drawn into: a larger colour and depth target, and the finished picture
	// it is scaled down to, with straight alpha. Belongs to one device and one picture at a time.
	class Surface
	{
	public:
		static constexpr std::uint32_t MAX_SIZE = 4096;

		// a_supersample is 1 to 4 a side, lowered where the target would pass MAX_SIZE.
		[[nodiscard]] static std::expected<Surface, std::string> Create(ID3D11Device* a_device, std::uint32_t a_width, std::uint32_t a_height,
		                                                                std::uint32_t a_supersample = 2, Format a_format = Format::kRGBA8);
		// With the size and channel order of a_texture, for CopyTo(). Fails if that would refuse it.
		[[nodiscard]] static std::expected<Surface, std::string> CreateFor(ID3D11Texture2D* a_texture, std::uint32_t a_supersample = 2);

		Surface(Surface&&) noexcept;
		Surface& operator=(Surface&&) noexcept;
		~Surface();

		// The finished picture. ImGui takes the view as an ImTextureID.
		[[nodiscard]] ID3D11Texture2D*          Texture() const;
		[[nodiscard]] ID3D11ShaderResourceView* View() const;
		[[nodiscard]] std::uint32_t             Width() const;
		[[nodiscard]] std::uint32_t             Height() const;
		[[nodiscard]] Format                    ColourFormat() const;

		// Copies the finished picture on the GPU into a texture of the same device, size and
		// channel order, e.g. one the game registered for Scaleform. False if it can't take it: it
		// must be a single default-usage texture without mips, which would keep the old picture.
		bool CopyTo(ID3D11DeviceContext* a_context, ID3D11Texture2D* a_destination) const;

	private:
		friend class Renderer;
		struct State;
		explicit Surface(std::unique_ptr<State> a_state);

		// members
		std::unique_ptr<State> state;
	};

	// Applied to lit shapes after the light. The defaults change nothing but roll off highlights.
	// Values past a range are clamped to it, and those that are not finite count as 1, as in FUCK.
	struct Grade
	{
		float exposure = 1.0f;    // 0.25 to 4
		float saturation = 1.0f;  // 0 to 3
		float contrast = 1.0f;    // 0.25 to 3
		bool  rollOff = true;     // off keeps colours exact and clips them, effect shells included
	};
	// Of FUCK's portraits. Goes with PortraitLight().
	inline constexpr Grade PORTRAIT_GRADE{ .exposure = 1.2f, .saturation = 1.1f };

	struct Scene
	{
		std::span<const Mesh> meshes;
		View                  view;
		Light                 light;
		Grade                 grade;
		bool                  transparent = false;  // clear instead of the backdrop
		float                 backdropLift = 0.0f;  // brightens the backdrop, e.g. behind dark hair
	};

	// Shaders and states of one device. Draw() changes nothing in here, so one renderer serves
	// several contexts at once, each with its own surface.
	class Renderer
	{
	public:
		[[nodiscard]] static std::expected<Renderer, std::string> Create(ID3D11Device* a_device);

		Renderer(Renderer&&) noexcept;
		Renderer& operator=(Renderer&&) noexcept;
		~Renderer();

		// Draws and scales down. Only records commands: it never waits for the GPU. Blended meshes
		// are sorted farthest first when all have bounds, and keep their order otherwise.
		// On the game's immediate context, wrap it in a StateGuard.
		bool Draw(ID3D11DeviceContext* a_context, const Scene& a_scene, Surface& a_surface) const;

	private:
		struct State;
		explicit Renderer(std::unique_ptr<State> a_state);

		// members
		std::unique_ptr<State> state;
	};

	// Puts back what Draw() changes in a context, and lifts a predicate meanwhile, which could skip
	// the drawing. For drawing in the middle of the game's frame. Not kept: unordered access views
	// of the output merger past slot 7, which only Direct3D 11.1 has. Does nothing for null.
	class StateGuard
	{
	public:
		explicit StateGuard(ID3D11DeviceContext* a_context);
		~StateGuard();
		StateGuard(const StateGuard&) = delete;
		StateGuard& operator=(const StateGuard&) = delete;

	private:
		struct State;

		// members
		std::unique_ptr<State> state;
	};
}
