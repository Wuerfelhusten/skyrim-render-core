#include "examples.h"

#include <render/Save.h>

void Save(const render::Image& a_image, const std::filesystem::path& a_folder)
{
	render::WriteFile(a_folder / "model.png", render::EncodePNG(a_image).value()).value();
	render::WriteFile(a_folder / "model.dds", render::EncodeBC7(a_image).value()).value();
}
