#pragma once
#include "render/Ref.h"
#include "render/Renderer.h"

#include <cstdint>
#include <expected>
#include <string>
#include <vector>

struct ID3D11CommandList;
struct ID3D11Device;
struct ID3D11DeviceContext;
struct ID3D11Query;
struct ID3D11Texture2D;

namespace render
{
	enum class Progress : std::uint8_t
	{
		kDone,
		kBusy,  // the GPU isn't there yet: ask again next frame
		kFailed,
	};

	// Finished commands, ready to run on the device's immediate context.
	struct Recording
	{
		Ref<ID3D11CommandList> commands;
		Ref<ID3D11Query>       finished;
	};

	// Records on a deferred context, on any thread, so the render thread only submits. One
	// thread at a time per recorder.
	class Recorder
	{
	public:
		// Fails on a device created for a single thread.
		[[nodiscard]] static std::expected<Recorder, std::string> Create(ID3D11Device* a_device);

		// To draw and copy with until Finish(). Starts from a clear state.
		[[nodiscard]] ID3D11DeviceContext*                  Context() const { return context.Get(); }
		[[nodiscard]] std::expected<Recording, std::string> Finish();

	private:
		// members
		Ref<ID3D11Device>        device;
		Ref<ID3D11DeviceContext> context;
	};

	// Runs recordings one after the other, never a second one while the GPU works on the first.
	// Call it where the immediate context may be used (render thread or renderer lock). The
	// context's state is kept.
	class Submitter
	{
	public:
		// kDone: submitted, not finished; ask Poll() or Readback::TryRead() for that. kBusy and
		// kFailed: this recording was not run. a_flush starts the GPU at once: set it on a private
		// device, which never presents and so would stay busy forever, but not on the game's.
		[[nodiscard]] Progress TrySubmit(ID3D11DeviceContext* a_immediate, const Recording& a_recording, bool a_flush = false);
		// kDone once the last recording has run on the GPU. Never flushes.
		[[nodiscard]] Progress Poll(ID3D11DeviceContext* a_immediate);

	private:
		// members
		Ref<ID3D11Query> inFlight;
	};

	// Tightly packed 8-bit RGBA with straight alpha, whatever the surface's channel order.
	struct Image
	{
		std::uint32_t             width = 0;
		std::uint32_t             height = 0;
		std::vector<std::uint8_t> rgba;
	};

	// A picture on its way to the CPU. A default-constructed one refuses everything.
	class Readback
	{
	public:
		[[nodiscard]] static std::expected<Readback, std::string> Create(const Surface& a_surface);

		// Queues the copy; may be recorded. False, with nothing queued, unless the surface has the
		// device, size and format of the one given to Create().
		[[nodiscard]] bool Copy(ID3D11DeviceContext* a_context, const Surface& a_surface);
		// Once the copy was submitted, on the immediate context. Never waits.
		[[nodiscard]] Progress TryRead(ID3D11DeviceContext* a_immediate, Image& a_out);
		// Waits for the GPU: for private devices and tools, not for the game's frame.
		[[nodiscard]] Progress Read(ID3D11DeviceContext* a_immediate, Image& a_out);

	private:
		[[nodiscard]] Progress Map(ID3D11DeviceContext* a_immediate, Image& a_out, bool a_wait);

		// members
		Ref<ID3D11Texture2D> staging;
		std::uint32_t        width = 0;
		std::uint32_t        height = 0;
		Format               format = Format::kRGBA8;
	};
}
