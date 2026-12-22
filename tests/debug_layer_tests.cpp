// Everything once under Direct3D's debug layer, which reports what else goes unnoticed.
#include "Rig.h"
#include "Scenes.h"

int main()
{
	const auto rig = Rig::Debug();
	if (!rig) {
		return Skip("the debug layer is not installed (Windows feature \"Graphics Tools\")");
	}
	auto surface = render::Surface::Create(rig->d3d, 96, 64, 2).value();
	auto readback = render::Readback::Create(surface).value();
	auto recorder = render::Recorder::Create(rig->d3d).value();
	for (const auto& scene : scenes::All(rig->d3d)) {
		const auto view = render::Frame(render::BoundsOf(scene.meshes).value(), {}, 1.5f);
		for (const bool transparent : { false, true }) {
			const render::Scene drawn{ .meshes = scene.meshes, .view = view, .light = render::StudioLight({}), .transparent = transparent };
			{
				const render::StateGuard guard(rig->context);
				Check(rig->renderer->Draw(rig->context, drawn, surface), "immediate draw");
			}
			const auto expected = rig->Read(surface);
			Check(rig->renderer->Draw(recorder.Context(), drawn, surface) && readback.Copy(recorder.Context(), surface), "deferred draw");
			const auto        recording = recorder.Finish().value();
			render::Submitter submitter;
			Check(submitter.TrySubmit(rig->context, recording, true) == render::Progress::kDone, "submit");
			Check(Difference(expected, rig->Read(readback)) == 0, "deferred and immediate give the same picture");
		}
	}
	rig->CheckMessages();
	return Finish("debug layer");
}
