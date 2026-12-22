// Recording, submitting and reading back without waiting; targets other than square RGBA.
#include "Scenes.h"

#include "render/Async.h"
#include "render/Device.h"

#include <d3d11sdklayers.h>

#include <chrono>
#include <thread>
#include <wrl/client.h>

namespace
{
	using Microsoft::WRL::ComPtr;

	render::Image Wait(render::Readback& a_readback, ID3D11DeviceContext* a_context)
	{
		render::Image image;
		Require(a_readback.Read(a_context, image) == render::Progress::kDone, "read");
		return image;
	}

	int Difference(const render::Image& a_a, const render::Image& a_b)
	{
		Require(a_a.rgba.size() == a_b.rgba.size() && !a_a.rgba.empty(), "same size");
		int largest = 0;
		for (std::size_t i = 0; i < a_a.rgba.size(); ++i) {
			largest = std::max(largest, std::abs(int(a_a.rgba[i]) - int(a_b.rgba[i])));
		}
		return largest;
	}
}

int main()
{
	auto       device = render::PrivateDevice::Create(true, true);
	const bool layers = device.has_value();
	if (!layers) {
		std::cout << "debug layer not installed, running without\n";
		device = render::PrivateDevice::Create(true);
	}
	Require(device.has_value(), "software device");
	auto* const d3d = device->device.Get();
	auto* const context = device->context.Get();
	{
		auto renderer = render::Renderer::Create(d3d);
		Require(renderer.has_value(), "renderer");
		const auto           all = scenes::All(d3d);
		const auto&          meshes = all.back().meshes;
		const auto           bounds = render::BoundsOf(meshes).value();
		const render::Camera camera{ .yaw = 30.0f };
		const auto           scene = [&](float a_aspect) { return render::Scene{ .meshes = meshes, .view = render::Frame(bounds, camera, a_aspect), .light = render::StudioLight(camera), .transparent = true }; };

		auto surface = render::Surface::Create(d3d, 96, 64, 2);
		Require(surface.has_value(), "surface");
		auto readback = render::Readback::Create(*surface).value();
		Check(renderer->Draw(context, scene(1.5f), *surface), "immediate draw");
		readback.Copy(context, *surface);
		const auto expected = Wait(readback, context);
		Check(expected.width == 96 && expected.height == 64, "not square");

		// Recorded in another thread, then submitted.
		auto recorder = render::Recorder::Create(d3d);
		Require(recorder.has_value(), "recorder");
		std::expected<render::Recording, std::string> recording;
		std::jthread([&] {
			Check(renderer->Draw(recorder->Context(), scene(1.5f), *surface), "deferred draw");
			readback.Copy(recorder->Context(), *surface);
			recording = recorder->Finish();
		}).join();
		Require(recording.has_value(), "recording");

		render::Submitter submitter;
		Check(submitter.Poll(context) == render::Progress::kDone, "nothing in flight at first");
		const D3D11_VIEWPORT viewport{ 1, 2, 3, 4, 0, 1 };
		context->RSSetViewports(1, &viewport);
		Check(submitter.TrySubmit(context, *recording) == render::Progress::kDone, "first submit");
		D3D11_VIEWPORT after{};
		UINT           count = 1;
		context->RSGetViewports(&count, &after);
		Check(count == 1 && after.Width == 3, "submitting keeps the context's state");

		// Nothing was flushed, so the GPU can't have finished: these must say busy, not wait.
		Check(submitter.TrySubmit(context, *recording) == render::Progress::kBusy, "a second submit is refused while the first runs");
		render::Image polled;
		context->Flush();
		const auto limit = std::chrono::steady_clock::now() + std::chrono::seconds(10);
		auto       progress = render::Progress::kBusy;
		while ((progress = readback.TryRead(context, polled)) == render::Progress::kBusy && std::chrono::steady_clock::now() < limit) {
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
		Require(progress == render::Progress::kDone, "polled read finishes");
		Check(Difference(expected, polled) == 0, "deferred and immediate give the same picture");
		while (submitter.Poll(context) == render::Progress::kBusy && std::chrono::steady_clock::now() < limit) {
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
		Check(submitter.TrySubmit(context, *recording) == render::Progress::kDone, "free again afterwards");

		// Into a texture somebody else made, in BGRA.
		D3D11_TEXTURE2D_DESC    desc{ 96, 64, 1, 1, DXGI_FORMAT_B8G8R8A8_UNORM_SRGB, { 1, 0 }, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE };
		ComPtr<ID3D11Texture2D> foreign;
		Require(SUCCEEDED(d3d->CreateTexture2D(&desc, nullptr, &foreign)), "foreign texture");
		Check(!surface->CopyTo(context, foreign.Get()), "wrong channel order is refused");
		auto matching = render::Surface::CreateFor(foreign.Get());
		Require(matching.has_value() && matching->ColourFormat() == render::Format::kBGRA8, "surface for a foreign texture");
		Check(renderer->Draw(context, scene(1.5f), *matching) && matching->CopyTo(context, foreign.Get()), "copy into a foreign texture");
		auto swapped = render::Readback::Create(*matching).value();
		swapped.Copy(context, *matching);
		Check(Difference(expected, Wait(swapped, context)) == 0, "BGRA reads back as the same RGBA");
		ComPtr<ID3D11Texture2D> staging;
		desc.Usage = D3D11_USAGE_STAGING, desc.BindFlags = 0, desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
		Require(SUCCEEDED(d3d->CreateTexture2D(&desc, nullptr, &staging)), "staging");
		context->CopyResource(staging.Get(), foreign.Get());
		D3D11_MAPPED_SUBRESOURCE mapped{};
		Require(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)), "map");
		const auto* pixel = static_cast<const std::uint8_t*>(mapped.pData) + 32 * mapped.RowPitch + 48 * 4;
		const auto* want = expected.rgba.data() + (32 * 96 + 48) * 4;
		Check(want[3] && pixel[0] == want[2] && pixel[1] == want[1] && pixel[2] == want[0] && pixel[3] == want[3], "the foreign texture holds the picture");
		context->Unmap(staging.Get(), 0);

		// A guard puts back what drawing changes.
		{
			context->RSSetViewports(1, &viewport);
			const render::StateGuard guard(context);
			(void)renderer->Draw(context, scene(1.5f), *surface);
		}
		context->RSGetViewports(&(count = 1), &after);
		Check(after.Width == 3, "state guard");

		// Exact colours when the roll-off is off.
		render::Material white;
		white.effect = true;
		white.effectColour = { 0.95f, 0.95f, 0.95f, 1.0f };
		auto ball = scenes::Ball(5);
		for (auto& v : ball.vertices) {
			v.r = v.g = v.b = v.a = 1.0f;
		}
		const std::vector flat{ scenes::Upload(d3d, ball, white) };
		for (const bool rollOff : { true, false }) {
			auto exact = scene(1.0f);
			exact.meshes = flat;
			exact.view = render::Frame(render::BoundsOf(flat).value(), {});
			exact.grade.rollOff = rollOff;
			auto target = render::Surface::Create(d3d, 16, 16, 1).value();
			Check(renderer->Draw(context, exact, target), "flat draw");
			auto read = render::Readback::Create(target).value();
			read.Copy(context, target);
			const auto image = Wait(read, context);
			const int  centre = image.rgba[(8 * 16 + 8) * 4];
			Check(centre == 242 ? !rollOff : rollOff, "roll-off can be turned off");
		}

		auto large = render::Surface::Create(d3d, 2048, 16, 4);
		Check(large.has_value(), "supersampling is lowered to fit");
		Check(!render::Surface::Create(d3d, 4097, 16) && !render::Surface::Create(d3d, 0, 16) && !render::Surface::Create(nullptr, 16, 16), "impossible surfaces are refused");
		ComPtr<ID3D11Device> single;
		Require(SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, D3D11_CREATE_DEVICE_SINGLETHREADED, nullptr, 0, D3D11_SDK_VERSION, &single, nullptr, nullptr)), "single-threaded device");
		Check(!render::Recorder::Create(single.Get()), "no recorder on a single-threaded device");
	}
	if (layers) {
		ComPtr<ID3D11InfoQueue> messages;
		Require(SUCCEEDED(d3d->QueryInterface(IID_PPV_ARGS(&messages))), "info queue");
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
		std::cout << "debug layer active\n";
	}
	if (!failures) {
		std::cout << "flow cases passed\n";
	}
	return failures != 0;
}
