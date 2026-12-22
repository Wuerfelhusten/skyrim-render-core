#include "render/game/Game.h"

#include <RE/Skyrim.h>

#include <Windows.h>
#include <d3d11.h>

namespace render::game
{
	ID3D11Device* Device()
	{
		auto* const renderer = RE::BSGraphics::Renderer::GetSingleton();
		return renderer ? reinterpret_cast<ID3D11Device*>(renderer->GetRuntimeData().forwarder) : nullptr;
	}

	ID3D11DeviceContext* Context()
	{
		auto* const renderer = RE::BSGraphics::Renderer::GetSingleton();
		return renderer ? reinterpret_cast<ID3D11DeviceContext*>(renderer->GetRuntimeData().context) : nullptr;
	}

	TryRendererLock::TryRendererLock()
	{
		if (auto* const renderer = RE::BSGraphics::Renderer::GetSingleton()) {
			auto* const lock = reinterpret_cast<CRITICAL_SECTION*>(&renderer->GetLock());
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
