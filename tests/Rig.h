#pragma once
// A device with a renderer, and pictures drawn on it.
#include "Check.h"

#include "render/Async.h"
#include "render/Device.h"
#include "render/Renderer.h"

#include <d3d11.h>
#include <d3d11sdklayers.h>

#include <algorithm>
#include <vector>
#include <wrl/client.h>

using Microsoft::WRL::ComPtr;

struct Rig
{
	explicit Rig(render::PrivateDevice a_device) :
		device(std::move(a_device)), d3d(device.device.Get()), context(device.context.Get())
	{
		auto created = render::Renderer::Create(d3d);
		Require(created.has_value(), created ? "" : created.error());
		renderer.emplace(std::move(*created));
	}

	// The software renderer, as its pictures don't depend on the machine.
	[[nodiscard]] static Rig Software()
	{
		auto created = render::PrivateDevice::Create(true);
		Require(created.has_value(), "software device");
		return Rig(std::move(*created));
	}

	// Null: the debug layer isn't installed.
	[[nodiscard]] static std::optional<Rig> Debug()
	{
		auto created = render::PrivateDevice::Create(true, true);
		return created ? std::optional<Rig>(std::in_place, std::move(*created)) : std::nullopt;
	}

	[[nodiscard]] render::Image Read(const render::Surface& a_surface) const
	{
		auto readback = render::Readback::Create(a_surface);
		Require(readback.has_value() && readback->Copy(context, a_surface), "copy for reading");
		return Read(*readback);
	}

	[[nodiscard]] render::Image Read(render::Readback& a_readback) const
	{
		render::Image image;
		Require(a_readback.Read(context, image) == render::Progress::kDone, "read");
		return image;
	}

	[[nodiscard]] render::Image Shot(const render::Scene& a_scene, std::uint32_t a_width = 64, std::uint32_t a_height = 64, std::uint32_t a_supersample = 1) const
	{
		auto surface = render::Surface::Create(d3d, a_width, a_height, a_supersample);
		Require(surface.has_value(), "surface");
		Require(renderer->Draw(context, a_scene, *surface), "draw");
		return Read(*surface);
	}

	// Fails for everything the debug layer has to say, if it is there.
	void CheckMessages() const
	{
		ComPtr<ID3D11InfoQueue> messages;
		if (FAILED(d3d->QueryInterface(IID_PPV_ARGS(&messages)))) {
			return;
		}
		for (UINT64 i = 0; i < messages->GetNumStoredMessages(); ++i) {
			SIZE_T size = 0;
			messages->GetMessage(i, nullptr, &size);
			std::vector<char> bytes(size);
			auto*             message = reinterpret_cast<D3D11_MESSAGE*>(bytes.data());
			messages->GetMessage(i, message, &size);
			if (message->Severity <= D3D11_MESSAGE_SEVERITY_WARNING) {
				Check(false, std::string("debug layer: ") + message->pDescription);
			}
		}
	}

	// members
	render::PrivateDevice           device;
	ID3D11Device*                   d3d;
	ID3D11DeviceContext*            context;
	std::optional<render::Renderer> renderer;
};

// The largest difference of any value.
[[nodiscard]] inline int Difference(const render::Image& a_a, const render::Image& a_b)
{
	Require(a_a.rgba.size() == a_b.rgba.size() && !a_a.rgba.empty(), "same size");
	int largest = 0;
	for (std::size_t i = 0; i < a_a.rgba.size(); ++i) {
		largest = std::max(largest, std::abs(int(a_a.rgba[i]) - int(a_b.rgba[i])));
	}
	return largest;
}

enum Channel
{
	kRed,
	kGreen,
	kBlue,
	kAlpha,
};

[[nodiscard]] inline int Centre(const render::Image& a_image, Channel a_channel)
{
	return a_image.rgba[(static_cast<std::size_t>(a_image.height / 2) * a_image.width + a_image.width / 2) * 4 + a_channel];
}

[[nodiscard]] inline std::size_t Covered(const render::Image& a_image)
{
	std::size_t covered = 0;
	for (std::size_t i = kAlpha; i < a_image.rgba.size(); i += 4) {
		covered += a_image.rgba[i] != 0;
	}
	return covered;
}

// Seen from the front, without the backdrop. The frame is that of a box from -10 to 10, whatever is in it.
[[nodiscard]] inline render::Scene Front(std::span<const render::Mesh> a_meshes, float a_aspect = 1.0f)
{
	constexpr render::Bounds BOX{ { -10.0f, -10.0f, -10.0f }, { 10.0f, 10.0f, 10.0f } };
	return { .meshes = a_meshes, .view = render::Frame(BOX, {}, a_aspect), .light = render::StudioLight({}), .transparent = true };
}
