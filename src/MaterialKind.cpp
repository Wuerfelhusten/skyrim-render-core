#include "render/MaterialKind.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>

namespace render
{
	MaskKind ClassifyMask(std::span<const Texel> a_texels)
	{
		constexpr int OPAQUE_ALPHA = 255;
		constexpr int GREY_TOLERANCE = 8;  // block compression shifts a grey a little

		std::size_t opaque = 0;
		std::size_t coloured = 0;
		for (const auto& [r, g, b, a] : a_texels) {
			opaque += a == OPAQUE_ALPHA;
			coloured += std::abs(r - g) > GREY_TOLERANCE || std::abs(r - b) > GREY_TOLERANCE;
		}
		// An opaque alpha holds no height. A grey mask with an alpha is an ordinary one saved in the wrong
		// format, and read as complex it would turn all of its shine to metal.
		if (a_texels.empty() || opaque > a_texels.size() / 2 || coloured * 100 < a_texels.size()) {
			return MaskKind::kPlain;
		}
		return MaskKind::kComplex;
	}

	bool IsPlaceholderCube(std::string_view a_path)
	{
		constexpr std::string_view NAME = "dynamic1pxcubemap";
		return !std::ranges::search(a_path, NAME, {}, [](unsigned char a_c) { return static_cast<char>(std::tolower(a_c)); }).empty();
	}
}
