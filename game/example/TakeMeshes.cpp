// The example of render/game/Capture.h. Compiled to keep it true; not part of the game layer.
#include "render/game/Capture.h"

std::vector<render::Mesh> TakeMeshes(render::game::Capture& a_capture)  // once a frame, on the game thread
{
	std::vector<render::Mesh> meshes;
	if (a_capture.Step() == render::Progress::kDone) {
		for (const auto& shape : a_capture.Take()) {
			if (const auto decoded = render::Decode(shape)) {
				if (auto mesh = render::Upload(render::game::Device(), *decoded)) {
					meshes.push_back(std::move(*mesh));
				}
			}
		}
	}
	return meshes;
}
