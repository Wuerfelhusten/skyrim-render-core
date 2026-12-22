#pragma once
#include "render/Material.h"

#include <RE/Skyrim.h>

namespace render::game
{
	// Sets a_out's blend mode and alpha cutoff; a null property is an opaque surface.
	void ReadAlpha(const RE::NiAlphaProperty* a_property, Material& a_out);
}
