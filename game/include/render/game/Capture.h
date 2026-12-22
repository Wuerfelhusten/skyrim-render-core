#pragma once
#include "render/Async.h"
#include "render/Decode.h"
#include "render/game/Game.h"

#include <chrono>
#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace RE
{
	class NiAVObject;
	class NiProperty;
}

// From an object of the game to meshes, in three steps: Capture copies the raw bytes on the game
// thread, a bit each frame; Decode() and Upload() may run on any thread.
//
//	std::vector<render::Mesh> TakeMeshes(render::game::Capture& a_capture)  // once a frame, on the game thread
//	{
//		std::vector<render::Mesh> meshes;
//		if (a_capture.Step() == render::Progress::kDone) {
//			for (const auto& shape : a_capture.Take()) {
//				if (const auto decoded = render::Decode(shape)) {
//					if (auto mesh = render::Upload(render::game::Device(), *decoded)) {
//						meshes.push_back(std::move(*mesh));
//					}
//				}
//			}
//		}
//		return meshes;
//	}
//
// Not captured, but reported in Skipped(): unskinned shapes whose vertices the game keeps on the
// GPU only, as reading them back would wait for it, and anything that is no triangle shape.
namespace render::game
{
	// The look of a single shape, for a plugin that has the geometry already: its shader property
	// and its alpha property, which may be null. For DecodeMaterial(). Empty for no lighting or
	// effect shader. On the game thread, with the properties kept alive by the caller.
	[[nodiscard]] std::optional<RawMaterial> ReadMaterial(RE::NiProperty* a_shader, RE::NiProperty* a_alpha);

	struct CaptureOptions
	{
		std::chrono::microseconds budget{ 2000 };            // a step ends once it took this long, but takes a shape at least
		bool                      ignoreRootCulled = false;  // for a model that is hidden as a whole

		// Dynamic shapes, e.g. a head's, take their positions from the shape of the same name below
		// this one, or below its child geometrySourceNode, if both have the same triangles.
		RE::NiAVObject* geometrySource = nullptr;
		std::string     geometrySourceNode;
		std::string     geometryReferenceBone;  // where both skeletons are compared, e.g. "NPC Head [Head]"
	};

	struct SkippedShape
	{
		std::string name;
		std::string reason;
	};

	// Create, step and destroy it on the game thread, as it holds references to the game's objects.
	// A model with a parent may be animated between two frames, so its transforms, bones and
	// morphs are all read in one step, however long that takes; only the rest is spread out.
	class Capture
	{
	public:
		explicit Capture(RE::NiAVObject* a_model, const CaptureOptions& a_options = {});
		Capture(Capture&&) noexcept;
		Capture& operator=(Capture&&) noexcept;
		~Capture();

		// Never waits for the renderer or a skeleton: kBusy if another thread has either, or if
		// there is more to do. kFailed if there is no model or its scale is zero. A model without
		// a drawable shape is kDone with none.
		[[nodiscard]] Progress Step();

		// The shapes, once Step() said kDone. Free of the game's objects, so they may go to any
		// thread and be released there.
		[[nodiscard]] std::vector<RawShape> Take();
		// What was left out and why: whole shapes, or single partitions of one.
		[[nodiscard]] const std::vector<SkippedShape>& Skipped() const;
		// Shapes for which the geometry source has one of the same name. None although a source was
		// given: it or geometrySourceNode is the wrong one. Decoded::usedSource tells if it fits.
		[[nodiscard]] std::size_t SourceMatches() const;

	private:
		struct State;

		// members
		std::unique_ptr<State> state;
	};
}
