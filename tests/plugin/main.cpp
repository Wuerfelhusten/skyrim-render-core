// F10 renders the reference selected in the console, else the player: the whole model and the
// head alone. Pictures go to Data/SKSE/Plugins/RenderCoreTest, everything else to the log.
#include <RE/Skyrim.h>
#include <SKSE/SKSE.h>

#include <render/Device.h>
#include <render/Save.h>
#include <render/game/Capture.h>

#include <DirectXPackedVector.h>
#include <atomic>
#include <chrono>
#include <cstring>
#include <future>
#include <thread>

namespace
{
	using namespace std::literals;
	namespace logger = SKSE::log;
	using Clock = std::chrono::steady_clock;
	using render::Progress;

	constexpr std::uint32_t F10 = 0x44;
	constexpr auto          FRAME = 10ms;
	constexpr auto          PATIENCE = 10s;

	std::atomic_bool busy = false;

	[[nodiscard]] double Milliseconds(Clock::duration a_time) { return std::chrono::duration<double, std::milli>(a_time).count(); }

	// Runs a_work on the game thread and waits for it. Never call it from there.
	template <class Work>
	auto OnGameThread(Work a_work) -> std::invoke_result_t<Work>
	{
		auto task = std::make_shared<std::packaged_task<std::invoke_result_t<Work>()>>(std::move(a_work));
		auto result = task->get_future();
		SKSE::GetTaskInterface()->AddTask([task] { (*task)(); });
		return result.get();
	}

	// Once a frame until it is no longer busy.
	template <class Work>
	Progress Repeat(const char* a_what, Work a_work)
	{
		const auto limit = Clock::now() + PATIENCE;
		int        tries = 1;
		auto       progress = OnGameThread(a_work);
		for (; progress == Progress::kBusy && Clock::now() < limit; ++tries) {
			std::this_thread::sleep_for(FRAME);
			progress = OnGameThread(a_work);
		}
		logger::info("  {}: {} after {} tries", a_what, progress == Progress::kDone ? "done" : progress == Progress::kBusy ? "GAVE UP, still busy"
		                                                                                                                   : "FAILED",
		             tries);
		return progress;
	}

	// The question the file data left open: does the memory follow the same rules?
	void LogSkin(const render::RawShape& a_shape)
	{
		std::string partitions;
		for (const auto& partition : a_shape.partitions) {
			partitions += std::format(" [buffer {}, {} triangles, visible {}]", static_cast<int>(partition.buffer), partition.triangles, partition.visible);
		}
		int highest = -1;
		for (const auto& buffer : a_shape.buffers) {
			const auto stride = render::VertexStride(buffer.descriptor);
			const auto skin = static_cast<std::uint32_t>(buffer.descriptor >> (4 * 6 + 2)) & 0x3C;
			if (!(buffer.descriptor & (1ull << (44 + 6))) || !stride || skin + 12 > stride) {
				continue;
			}
			for (std::size_t at = 0; at + stride <= buffer.bytes.size(); at += stride) {
				for (int k = 0; k < 4; ++k) {
					std::uint16_t half;
					std::memcpy(&half, buffer.bytes.data() + at + skin + k * 2, sizeof(half));
					if (DirectX::PackedVector::XMConvertHalfToFloat(half) > 1e-6f) {
						highest = std::max(highest, static_cast<int>(buffer.bytes[at + skin + 8 + k]));
					}
				}
			}
		}
		logger::info("  shape '{}': {} vertices, {} buffers, {} bones, highest bone used {}{}{}", a_shape.name, a_shape.vertexCount, a_shape.buffers.size(), a_shape.bones.size(), highest,
		             highest >= static_cast<int>(a_shape.bones.size()) ? " BEYOND THE SKELETON" : "", partitions);
	}

	struct Job
	{
		std::string                          name;
		RE::NiPointer<RE::NiAVObject>        model;
		bool                                 face = false;
		std::optional<render::game::Capture> capture;
	};

	void Render(const std::shared_ptr<Job>& a_job)
	{
		logger::info("{}", a_job->name);
		const auto start = Clock::now();
		double     longest = 0.0;
		OnGameThread([&] { a_job->capture.emplace(a_job->model.get()); });
		const auto                    captured = Repeat("capture", [&] {
            const auto before = Clock::now();
            const auto progress = a_job->capture->Step();
            longest = std::max(longest, Milliseconds(Clock::now() - before));
            return progress;
        });
		std::vector<render::RawShape> shapes;
		OnGameThread([&] {
			if (captured == Progress::kDone) {
				shapes = a_job->capture->Take();
			}
			for (const auto& skipped : a_job->capture->Skipped()) {
				logger::info("  skipped '{}': {}", skipped.name, skipped.reason);
			}
			// The references to the game's objects go on its own thread.
			a_job->capture.reset();
			a_job->model.reset();
		});
		logger::info("  {} shapes in {:.1f} ms, longest step {:.2f} ms", shapes.size(), Milliseconds(Clock::now() - start), longest);

		auto* const               device = render::game::Device();
		std::vector<render::Mesh> meshes;
		for (const auto& shape : shapes) {
			LogSkin(shape);
			const auto decoded = render::Decode(shape);
			if (!decoded) {
				logger::info("    not drawn: {}", decoded.error());
				continue;
			}
			if (decoded->droppedTriangles || decoded->missingInfluences || decoded->unposedVertices || decoded->texturesPending) {
				logger::info("    {} triangles dropped, {} weights without a bone, {} vertices unposed, textures pending: {}", decoded->droppedTriangles, decoded->missingInfluences, decoded->unposedVertices, decoded->texturesPending);
			}
			if (auto mesh = render::Upload(device, *decoded)) {
				meshes.push_back(std::move(*mesh));
			}
		}
		auto bounds = render::BoundsOf(meshes, a_job->face);
		if (!bounds) {
			bounds = render::BoundsOf(meshes);
		}
		if (!bounds) {
			logger::error("  nothing to draw");
			return;
		}

		static auto renderer = render::Renderer::Create(device);
		static auto recorder = render::Recorder::Create(device);
		static auto spare = render::PrivateDevice::Create();
		auto        surface = render::Surface::Create(device, 1024, 1024, 2);
		if (!renderer || !recorder || !surface) {
			logger::error("  {}{}{}", renderer ? "" : renderer.error(), recorder ? "" : recorder.error(), surface ? "" : surface.error());
			return;
		}
		auto readback = render::Readback::Create(*surface);
		if (!readback) {
			logger::error("  {}", readback.error());
			return;
		}
		static render::Submitter submitter;
		for (const float yaw : { 0.0f, 35.0f, 180.0f }) {
			const render::Camera camera{ .yaw = yaw };
			const bool           drawn = renderer->Draw(recorder->Context(), { .meshes = meshes, .view = render::Frame(*bounds, camera), .light = render::PortraitLight(camera), .grade = render::PORTRAIT_GRADE }, *surface);
			const bool           copied = readback->Copy(recorder->Context(), *surface);
			const auto           recording = recorder->Finish();
			if (!drawn || !copied || !recording) {
				logger::error("  recording failed: {}", recording ? "draw or copy" : recording.error());
				return;
			}
			if (Repeat("submit", [&] {
					const render::game::TryRendererLock lock;
					return lock ? submitter.TrySubmit(render::game::Context(), *recording) : Progress::kBusy;
				}) != Progress::kDone) {
				return;
			}
			render::Image image;
			if (Repeat("read back", [&] {
					const render::game::TryRendererLock lock;
					return lock ? readback->TryRead(render::game::Context(), image) : Progress::kBusy;
				}) != Progress::kDone) {
				return;
			}
			const auto path = std::filesystem::path("Data/SKSE/Plugins/RenderCoreTest") / std::format("{}-{}.png", a_job->name, static_cast<int>(yaw));
			const auto png = render::EncodePNG(image);
			const auto dds = render::EncodeBC7(image, spare ? spare->device.Get() : nullptr);
			for (const auto* file : { &png, &dds }) {
				const auto written = *file ? render::WriteFile(file == &png ? path : std::filesystem::path(path).replace_extension(".dds"), **file) : std::unexpected(file->error());
				if (!written) {
					logger::error("  {}", written.error());
				}
			}
			logger::info("  wrote {}", path.string());
		}
	}

	void Start()
	{
		RE::NiPointer<RE::TESObjectREFR> target = RE::Console::GetSelectedRef();
		if (!target) {
			target.reset(RE::PlayerCharacter::GetSingleton());
		}
		auto* const model = target ? target->Get3D(false) : nullptr;
		if (!model || busy.exchange(true)) {
			RE::DebugNotification(model ? "Render test: still at work" : "Render test: no model");
			return;
		}
		RE::DebugNotification("Render test: started");
		std::string name = std::format("{:08X}", target->GetFormID());
		auto        whole = std::make_shared<Job>(name + "-whole", RE::NiPointer<RE::NiAVObject>(model));
		auto* const head = target->GetFaceNodeSkinned();
		auto        face = head ? std::make_shared<Job>(name + "-head", RE::NiPointer<RE::NiAVObject>(head), true) : nullptr;
		std::thread([whole, face] {
			try {
				Render(whole);
				if (face) {
					Render(face);
				}
			} catch (const std::exception& e) {
				logger::error("{}", e.what());
			}
			logger::info("finished");
			busy = false;
			SKSE::GetTaskInterface()->AddTask([] { RE::DebugNotification("Render test: finished, see the log"); });
		}).detach();
	}

	class Keys : public RE::BSTEventSink<RE::InputEvent*>
	{
	public:
		RE::BSEventNotifyControl ProcessEvent(RE::InputEvent* const* a_events, RE::BSTEventSource<RE::InputEvent*>*) override
		{
			for (auto* event = a_events ? *a_events : nullptr; event; event = event->next) {
				const auto* button = event->AsButtonEvent();
				if (button && button->GetDevice() == RE::INPUT_DEVICE::kKeyboard && button->GetIDCode() == F10 && button->IsDown()) {
					SKSE::GetTaskInterface()->AddTask(Start);
				}
			}
			return RE::BSEventNotifyControl::kContinue;
		}
	};
}

SKSE_PLUGIN_VERSION = [] {
	SKSE::PluginVersionData v;
	v.PluginName("RenderCoreTest");
	v.PluginVersion({ 0, 1, 0, 0 });
	v.UsesAddressLibrary();
	v.UsesUpdatedStructs();
	v.versionIndependenceEx |= 1u << 1;  // Address Library format 5, for 1.7
	return v;
}();

SKSE_PLUGIN_LOAD(const SKSE::LoadInterface* a_skse)
{
	SKSE::Init(a_skse);
	logger::info("game {}", a_skse->RuntimeVersion().string());
	return SKSE::GetMessagingInterface()->RegisterListener([](SKSE::MessagingInterface::Message* a_message) {
		if (a_message->type == SKSE::MessagingInterface::kInputLoaded) {
			static Keys keys;
			RE::BSInputDeviceManager::GetSingleton()->AddEventSink(&keys);
		}
	});
}
