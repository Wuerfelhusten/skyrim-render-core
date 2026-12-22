// Recording, submitting and reading back without waiting.
#include "Rig.h"
#include "Scenes.h"

#include <chrono>
#include <thread>

namespace
{
	using namespace std::chrono_literals;
	using render::Progress;

	// Asks until something else than kBusy comes, for at most a_limit.
	template <class Ask>
	Progress Until(std::chrono::milliseconds a_limit, const Ask& a_ask)
	{
		const auto end = std::chrono::steady_clock::now() + a_limit;
		auto       progress = a_ask();
		while (progress == Progress::kBusy && std::chrono::steady_clock::now() < end) {
			std::this_thread::sleep_for(1ms);
			progress = a_ask();
		}
		return progress;
	}

	void TestRecording(const Rig& a_rig)
	{
		auto* const context = a_rig.context;
		const auto  ball = scenes::Upload(a_rig.d3d, scenes::Ball(10));
		const auto  scene = Front({ &ball, 1 }, 1.5f);
		auto        surface = render::Surface::Create(a_rig.d3d, 96, 64, 2).value();
		auto        readback = render::Readback::Create(surface).value();
		Check(a_rig.renderer->Draw(context, scene, surface) && readback.Copy(context, surface), "immediate draw");
		const auto expected = a_rig.Read(readback);
		Check(expected.width == 96 && expected.height == 64 && Covered(expected) > 500, "a picture that is not square");

		// Another picture into both, or a recording that does nothing would leave the expected one.
		Check(a_rig.renderer->Draw(context, Front({}, 1.5f), surface) && readback.Copy(context, surface), "empty draw");
		Check(Covered(a_rig.Read(readback)) == 0, "a readback can be used again");

		auto recorder = render::Recorder::Create(a_rig.d3d);
		Require(recorder.has_value(), "recorder");
		std::expected<render::Recording, std::string> recording;
		std::jthread([&] {
			Check(a_rig.renderer->Draw(recorder->Context(), scene, surface), "deferred draw");
			Check(readback.Copy(recorder->Context(), surface), "deferred copy");
			recording = recorder->Finish();
		}).join();
		Require(recording.has_value(), "recording");
		D3D11_VIEWPORT viewport{};
		UINT           count = 1;
		recorder->Context()->RSGetViewports(&count, &viewport);
		Check(count == 0, "the next recording starts from a clear state");

		render::Submitter submitter;
		Check(submitter.Poll(context) == Progress::kDone, "nothing in flight at first");
		viewport = { 1, 2, 3, 4, 0, 1 };
		context->RSSetViewports(1, &viewport);
		Check(submitter.TrySubmit(context, *recording) == Progress::kDone, "first submit");
		D3D11_VIEWPORT after{};
		context->RSGetViewports(&(count = 1), &after);
		Check(count == 1 && after.Width == 3, "submitting keeps the context's state");

		// The game's context decides when to flush, so without one these stay busy.
		Check(submitter.TrySubmit(context, *recording) == Progress::kBusy, "a second submit is refused while the first runs");
		Check(Until(100ms, [&] { return submitter.Poll(context); }) == Progress::kBusy, "asking does not flush");
		context->Flush();
		Check(Until(10s, [&] { return submitter.Poll(context); }) == Progress::kDone, "done after a flush");
		render::Image polled;
		Require(Until(10s, [&] { return readback.TryRead(context, polled); }) == Progress::kDone, "polled read finishes");
		Check(Difference(expected, polled) == 0, "deferred and immediate give the same picture");
		Check(submitter.TrySubmit(context, *recording) == Progress::kDone, "free again afterwards");
	}

	void TestPrivateFlush(const Rig& a_rig)
	{
		auto       surface = render::Surface::Create(a_rig.d3d, 64, 64).value();
		auto       recorder = render::Recorder::Create(a_rig.d3d).value();
		const auto ball = scenes::Upload(a_rig.d3d, scenes::Ball(10));
		Check(a_rig.renderer->Draw(recorder.Context(), Front({ &ball, 1 }), surface), "deferred draw");
		const auto        recording = recorder.Finish().value();
		render::Submitter submitter;
		Check(submitter.TrySubmit(a_rig.context, recording, true) == Progress::kDone, "submit and flush");
		// Not longer: after some seconds the driver may flush by itself.
		Check(Until(2s, [&] { return submitter.Poll(a_rig.context); }) == Progress::kDone, "done though nothing else flushes");
	}

	// So large that the software renderer can't be done by the time it is asked.
	void TestTryReadDoesNotWait(const Rig& a_rig)
	{
		const auto ball = scenes::Upload(a_rig.d3d, scenes::Ball(10));
		auto       surface = render::Surface::Create(a_rig.d3d, 1024, 1024, 4).value();
		auto       readback = render::Readback::Create(surface).value();
		auto       recorder = render::Recorder::Create(a_rig.d3d).value();
		Check(a_rig.renderer->Draw(recorder.Context(), Front({ &ball, 1 }), surface) && readback.Copy(recorder.Context(), surface), "large deferred draw");
		const auto        recording = recorder.Finish().value();
		render::Submitter submitter;
		Check(submitter.TrySubmit(a_rig.context, recording) == Progress::kDone, "large submit");
		render::Image image;
		Check(readback.TryRead(a_rig.context, image) == Progress::kBusy && image.rgba.empty(), "TryRead() does not wait");
		Check(Centre(a_rig.Read(readback), kAlpha) == 255, "Read() does");
	}

	void TestRefusals(const Rig& a_rig)
	{
		auto* const context = a_rig.context;
		const auto  create = [&](std::uint32_t a_width, std::uint32_t a_height, render::Format a_format = render::Format::kRGBA8) { return render::Surface::Create(a_rig.d3d, a_width, a_height, 1, a_format).value(); };
		const auto  surface = create(64, 64);
		auto        readback = render::Readback::Create(surface).value();
		Check(readback.Copy(context, surface) && !readback.Copy(nullptr, surface), "copying needs a context");
		Check(!readback.Copy(context, create(128, 64)) && !readback.Copy(context, create(64, 128)) && !readback.Copy(context, create(64, 64, render::Format::kBGRA8)), "a surface that doesn't match is refused");
		const auto other = render::PrivateDevice::Create(true).value();
		Check(!readback.Copy(context, render::Surface::Create(other.device.Get(), 64, 64, 1).value()), "a surface of another device is refused");

		render::Image    image;
		render::Readback none;
		render::Recorder nothing;
		Check(!none.Copy(context, surface) && none.TryRead(context, image) == Progress::kFailed && none.Read(context, image) == Progress::kFailed, "a default readback");
		Check(!nothing.Finish() && !nothing.Context(), "a default recorder");
		const auto moved = std::move(readback);
		Check(!readback.Copy(context, surface) && readback.Read(context, image) == Progress::kFailed, "a moved-from readback");
		render::Submitter submitter;
		Check(submitter.TrySubmit(context, {}) == Progress::kFailed && submitter.TrySubmit(nullptr, {}) == Progress::kFailed && submitter.Poll(nullptr) == Progress::kFailed, "nothing to submit");

		ComPtr<ID3D11Device> single;
		Require(SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, D3D11_CREATE_DEVICE_SINGLETHREADED, nullptr, 0, D3D11_SDK_VERSION, &single, nullptr, nullptr)), "single-threaded device");
		Check(!render::Recorder::Create(single.Get()) && !render::Recorder::Create(nullptr), "no recorder on a single-threaded device");
	}
}

int main()
{
	const auto rig = Rig::Software();
	TestRecording(rig);
	TestPrivateFlush(rig);
	TestTryReadDoesNotWait(rig);
	TestRefusals(rig);
	return Finish("flow");
}
