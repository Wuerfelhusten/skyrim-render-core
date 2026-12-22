#pragma once
// FUCK's own drawing code, unchanged, to compare with.
#include "Check.h"

#include "render/Mesh.h"

#include <DirectXMath.h>
#include <d3d11.h>
#include <d3dcompiler.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>
#include <ranges>
#include <unordered_map>
#include <vector>
#include <wrl/client.h>

namespace reference
{
	using Microsoft::WRL::ComPtr;

	namespace logger
	{
		void error(const char* a_format, auto&&...) { std::cerr << "reference: " << a_format << '\n'; }
	}

	struct Request
	{
		bool  frameFace = false;
		float margin = 1.05f;
		float yaw = 0.0f;
		float pitch = 0.0f;
	};

#pragma warning(push, 0)
#include "reference/FuckDraw.inl"
#pragma warning(pop)

	inline Mesh Convert(const render::Mesh& a_in)
	{
		Mesh out;
#define COPY(a_field) out.a_field = a_in.a_field
#define SHARE(a_field) out.a_field = a_in.a_field.Get()
		SHARE(vertexBuffer), SHARE(indexBuffer), SHARE(diffuse), SHARE(faceTint), SHARE(detail), SHARE(normalMap), SHARE(glow), SHARE(envMap), SHARE(envMask), SHARE(palette);
		COPY(tangentNormals), COPY(uvTransform), COPY(envUntinted), COPY(envMaskInAlpha), COPY(envScale), COPY(normalTurn), COPY(faceGen), COPY(plain), COPY(specularStrength), COPY(specularPower);
		COPY(emissive), COPY(emissiveStrength), COPY(indexCount), COPY(tint), COPY(hasTint), COPY(useAlpha), COPY(blendAlpha), COPY(split), COPY(alpha), COPY(cutoff), COPY(min), COPY(max), COPY(hasBounds);
		COPY(twoSided), COPY(vertexAlpha), COPY(effect), COPY(windingFront), COPY(effectColour), COPY(effectScale), COPY(paletteAlpha), COPY(falloff), COPY(falloffData), COPY(additive), COPY(skinTint), COPY(skinTintColour);
#undef COPY
#undef SHARE
		return out;
	}
}
