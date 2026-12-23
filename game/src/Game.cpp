#include "render/game/Game.h"

#include <RE/Skyrim.h>

#include "Compat.h"

#include <d3d11.h>

namespace render::game
{
	ID3D11Device* Device()
	{
		auto* const renderer = RE::BSGraphics::Renderer::GetSingleton();
		return renderer ? reinterpret_cast<ID3D11Device*>(compat::RendererData(renderer).forwarder) : nullptr;
	}

	ID3D11DeviceContext* Context()
	{
		auto* const renderer = RE::BSGraphics::Renderer::GetSingleton();
		return renderer ? reinterpret_cast<ID3D11DeviceContext*>(compat::RendererData(renderer).context) : nullptr;
	}

	TryRendererLock::TryRendererLock()
	{
		if (auto* const renderer = RE::BSGraphics::Renderer::GetSingleton()) {
			auto* const lock = compat::RendererLock(renderer);
			if (TryEnterCriticalSection(lock)) {
				section = lock;
			}
		}
	}

	TryRendererLock::~TryRendererLock()
	{
		if (section) {
			LeaveCriticalSection(static_cast<CRITICAL_SECTION*>(section));
		}
	}
}
