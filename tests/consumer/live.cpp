#include "examples.h"

// The README's live view. Only compiled here, tests/flow_tests.cpp runs the same calls.
bool RecordAndSubmit(ID3D11Device* a_device, ID3D11DeviceContext* a_immediate, const render::Renderer& a_renderer,
                     const render::Scene& a_scene, render::Surface& a_surface)
{
	// Any thread: records on a deferred context.
	auto recorder = render::Recorder::Create(a_device).value();
	if (!a_renderer.Draw(recorder.Context(), a_scene, a_surface)) {
		return false;
	}
	const auto recording = recorder.Finish().value();

	// Render thread, once a frame until it is accepted.
	render::Submitter submitter;
	return submitter.TrySubmit(a_immediate, recording) == render::Progress::kDone;
}
