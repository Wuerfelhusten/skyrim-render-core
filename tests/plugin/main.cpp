// F10 renders the reference selected in the console, else the player: the whole model and the
// head alone. Pictures go to Data/SKSE/Plugins/RenderCoreTest, everything else to the log.
#include <RE/Skyrim.h>
#include <SKSE/SKSE.h>

#include <render/Device.h>
#include <render/Save.h>
#include <render/game/Capture.h>

#include "../../game/src/Guard.h"

#include <DirectXPackedVector.h>
#include <atomic>
#include <bit>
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

	// What only live memory can answer: do bone indices count the whole skin, do all partitions
	// hold the same vertices, and is triList what the GPU draws?
	struct PartitionFacts
	{
		std::uint32_t triangles = 0;
		std::uint32_t bones = 0;
		int           highestBone = -1;
		bool          noData = false;
		bool          sameVertices = false;
		bool          noTriList = false;
		bool          noRawIndices = false;
		bool          sameIndices = false;
		bool          noVertexMap = false;
		bool          noWeights = false;
		bool          noPalette = false;
	};

	void ReadPartition(const RE::NiSkinPartition& a_skin, std::uint32_t a_index, PartitionFacts& a_out)
	{
		const auto& part = a_skin.partitions[a_index];
		const auto* first = a_skin.partitions[0].buffData;
		const auto* data = part.buffData;
		a_out.triangles = part.triangles;
		a_out.bones = part.numBones;
		a_out.noVertexMap = !part.vertexMap;
		a_out.noWeights = !part.weights;
		a_out.noPalette = !part.bonePalette;
		a_out.noTriList = !part.triList;
		a_out.noData = !data || !data->rawVertexData;
		a_out.noRawIndices = !data || !data->rawIndexData;
		if (a_out.noData) {
			return;
		}
		const auto  descriptor = std::bit_cast<std::uint64_t>(data->vertexDesc);
		const auto  stride = render::VertexStride(descriptor);
		const auto  skin = static_cast<std::uint32_t>(descriptor >> (4 * 6 + 2)) & 0x3C;
		const auto  count = static_cast<std::size_t>(part.triangles) * 3;
		const auto* indices = part.triList ? part.triList : data->rawIndexData;
		a_out.sameVertices = first && first->rawVertexData && std::memcmp(first->rawVertexData, data->rawVertexData, std::size_t{ a_skin.vertexCount } * stride) == 0;
		a_out.sameIndices = part.triList && data->rawIndexData && std::memcmp(part.triList, data->rawIndexData, count * sizeof(std::uint16_t)) == 0;
		if (!indices || !(descriptor & (1ull << (44 + 6))) || skin + 12 > stride) {
			return;
		}
		for (std::size_t i = 0; i < count; ++i) {
			if (indices[i] >= a_skin.vertexCount) {
				continue;
			}
			const auto* bytes = data->rawVertexData + std::size_t{ indices[i] } * stride + skin;
			for (int k = 0; k < 4; ++k) {
				std::uint16_t half;
				std::memcpy(&half, bytes + k * 2, sizeof(half));
				if (DirectX::PackedVector::XMConvertHalfToFloat(half) > 1e-6f) {
					a_out.highestBone = std::max(a_out.highestBone, static_cast<int>(bytes[8 + k]));
				}
			}
		}
	}

	Progress LogSkins(RE::NiAVObject* a_model)
	{
		const render::game::TryRendererLock lock;
		if (!lock) {
			return Progress::kBusy;
		}
		RE::BSVisit::TraverseScenegraphGeometries(a_model, [](RE::BSGeometry* a_geometry) {
			const auto* instance = a_geometry->GetGeometryRuntimeData().skinInstance.get();
			const auto* skin = instance ? instance->skinPartition.get() : nullptr;
			if (!skin || !instance->skinData) {
				return RE::BSVisit::BSVisitControl::kContinue;
			}
			const auto bones = instance->skinData->GetBoneCount();
			logger::info("  skin '{}': {} bones, {} vertices, {} partitions", a_geometry->name.c_str(), bones, skin->vertexCount, skin->numPartitions);
			for (std::uint32_t i = 0; i < skin->numPartitions; ++i) {
				PartitionFacts f;
				if (!render::game::detail::Guarded([&] { ReadPartition(*skin, i, f); })) {
					logger::info("    {}: UNREADABLE", i);
					continue;
				}
				logger::info("    {}: {} triangles, {} bones, highest bone used {}{}{}, vertices {}, triList {}{}{}{}", i, f.triangles, f.bones, f.highestBone,
				             f.highestBone >= static_cast<int>(f.bones) ? " (counts the whole skin)" : "", f.highestBone >= static_cast<int>(bones) ? " BEYOND THE SKELETON" : "",
				             f.noData ? "MISSING" : f.sameVertices ? "as in partition 0"
				                                                   : "DIFFERENT from partition 0",
				             f.noTriList ? "missing" : f.noRawIndices ? "there, GPU list missing"
				                                   : f.sameIndices    ? "equals the GPU list"
				                                                      : "DIFFERS from the GPU list",
				             f.noVertexMap ? ", no vertexMap" : "", f.noWeights ? ", no weights" : "", f.noPalette ? ", no bonePalette" : "");
			}
			return RE::BSVisit::BSVisitControl::kContinue;
		});
		return Progress::kDone;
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
		Repeat("skins", [&] { return LogSkins(a_job->model.get()); });
		// The player's own model is hidden in first person.
		OnGameThread([&] { a_job->capture.emplace(a_job->model.get(), render::game::CaptureOptions{ .ignoreRootCulled = true }); });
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
			const auto decoded = render::Decode(shape);
			if (!decoded) {
				logger::info("  '{}' not drawn: {}{}", shape.name, decoded.error().text, decoded.error().texturesPending ? " (yet)" : "");
				continue;
			}
			if (decoded->droppedTriangles || decoded->missingInfluences || decoded->unposedVertices || decoded->texturesPending) {
				logger::info("  '{}': {} triangles dropped, {} weights without a bone, {} vertices unposed, textures pending: {}", shape.name, decoded->droppedTriangles, decoded->missingInfluences, decoded->unposedVertices, decoded->texturesPending);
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

		struct Gpu
		{
			std::expected<render::Renderer, std::string>      renderer;
			std::expected<render::Recorder, std::string>      recorder;
			std::expected<render::PrivateDevice, std::string> spare;
			render::Submitter                                 submitter;
		};
		// Never released: at exit the driver's threads are already gone.
		static auto& gpu = *new Gpu{ render::Renderer::Create(device), render::Recorder::Create(device), render::PrivateDevice::Create(), {} };
		auto& [renderer, recorder, spare, submitter] = gpu;
		auto surface = render::Surface::Create(device, 1024, 1024, 2);
		if (!renderer || !recorder || !surface) {
			logger::error("  {}{}{}", renderer ? "" : renderer.error(), recorder ? "" : recorder.error(), surface ? "" : surface.error());
			return;
		}
		auto readback = render::Readback::Create(*surface);
		if (!readback) {
			logger::error("  {}", readback.error());
			return;
		}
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
			RE::SendHUDMessage::ShowHUDMessage(model ? "Render test: still at work" : "Render test: no model");
			return;
		}
		RE::SendHUDMessage::ShowHUDMessage("Render test: started");
		std::string name = std::format("{:08X}", target->GetFormID());
		auto        whole = std::make_shared<Job>(name + "-whole", RE::NiPointer<RE::NiAVObject>(model));
		auto* const head = target->GetFaceNodeSkinned();
		auto        face = head ? std::make_shared<Job>(name + "-head", RE::NiPointer<RE::NiAVObject>(head), true) : nullptr;
		std::thread([whole = std::move(whole), face = std::move(face)]() mutable {
			for (const auto& job : { whole, face }) {
				try {
					if (job) {
						Render(job);
					}
				} catch (const std::exception& e) {
					logger::error("{}", e.what());
				}
			}
			logger::info("finished");
			busy = false;
			// The jobs may still hold the game's objects after an error; those go on its own thread.
			SKSE::GetTaskInterface()->AddTask([whole = std::move(whole), face = std::move(face)]() mutable {
				whole.reset();
				face.reset();
				RE::SendHUDMessage::ShowHUDMessage("Render test: finished, see the log");
			});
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
