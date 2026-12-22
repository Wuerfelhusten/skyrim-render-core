#include "render/game/Material.h"

namespace render::game
{
	void ReadAlpha(const RE::NiAlphaProperty* a_property, Material& a_out)
	{
		a_out.blend = Blend::kOpaque;
		a_out.alphaCutoff = -1.f;
		if (!a_property) {
			return;
		}
		if (a_property->GetAlphaBlending()) {
			const bool additive = a_property->GetDestBlendMode() == RE::NiAlphaProperty::AlphaFunction::kOne;
			a_out.blend = additive ? Blend::kAdditive : Blend::kAlpha;
		}
		if (a_property->GetAlphaTesting()) {
			a_out.alphaCutoff = a_property->alphaThreshold / 255.f;
		}
	}
}
