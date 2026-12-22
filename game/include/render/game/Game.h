#pragma once

struct ID3D11Device;
struct ID3D11DeviceContext;

namespace render::game
{
	// The game's own, as the types the rest of the library takes. Null before the game has created
	// them. Use the context on the render thread or under TryRendererLock only.
	[[nodiscard]] ID3D11Device*        Device();
	[[nodiscard]] ID3D11DeviceContext* Context();

	// The lock the game holds while it renders. Never waits: if it is false, try again next frame.
	// Keep it only for the few calls that need the immediate context, e.g. Submitter::TrySubmit().
	class TryRendererLock
	{
	public:
		TryRendererLock();
		~TryRendererLock();
		TryRendererLock(const TryRendererLock&) = delete;
		TryRendererLock& operator=(const TryRendererLock&) = delete;

		[[nodiscard]] explicit operator bool() const { return section != nullptr; }

	private:
		// members
		void* section = nullptr;
	};
}
