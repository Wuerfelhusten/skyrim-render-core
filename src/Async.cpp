#include "render/Async.h"

#include "D3D.h"

#include <cstring>
#include <utility>

namespace render
{
	std::expected<Recorder, std::string> Recorder::Create(ID3D11Device* a_device)
	{
		if (!a_device) {
			return std::unexpected("Recorder: no device");
		}
		if (a_device->GetCreationFlags() & D3D11_CREATE_DEVICE_SINGLETHREADED) {
			return std::unexpected("Recorder: the device was created for a single thread");
		}
		Recorder      result;
		detail::Steps step;
		result.device = Ref<ID3D11Device>(a_device);
		if (step(a_device->CreateDeferredContext(0, result.context.Put()), "Recorder context").Failed()) {
			return std::unexpected(step.error);
		}
		return result;
	}

	std::expected<Recording, std::string> Recorder::Finish()
	{
		if (!device || !context) {
			return std::unexpected("Recorder: not created");
		}
		constexpr D3D11_QUERY_DESC DESC{ D3D11_QUERY_EVENT };
		Recording                  result;
		detail::Steps              step;
		step(device->CreateQuery(&DESC, result.finished.Put()), "Recorder query");
		if (!step.Failed()) {
			context->End(result.finished.Get());
		}
		// Always finished, so a failure leaves no commands behind for the next recording.
		step(context->FinishCommandList(FALSE, result.commands.Put()), "Recorder command list");
		if (step.Failed()) {
			return std::unexpected(step.error);
		}
		return result;
	}

	Progress Submitter::Poll(ID3D11DeviceContext* a_immediate)
	{
		if (!a_immediate) {
			return Progress::kFailed;
		}
		if (!inFlight) {
			return Progress::kDone;
		}
		const auto result = a_immediate->GetData(inFlight.Get(), nullptr, 0, D3D11_ASYNC_GETDATA_DONOTFLUSH);
		if (result == S_FALSE) {
			return Progress::kBusy;
		}
		inFlight = nullptr;
		return result == S_OK ? Progress::kDone : Progress::kFailed;
	}

	Progress Submitter::TrySubmit(ID3D11DeviceContext* a_immediate, const Recording& a_recording, bool a_flush)
	{
		if (!a_immediate || !a_recording.commands) {
			return Progress::kFailed;
		}
		if (const auto last = Poll(a_immediate); last != Progress::kDone) {
			return last;
		}
		a_immediate->ExecuteCommandList(a_recording.commands.Get(), TRUE);
		if (a_flush) {
			a_immediate->Flush();
		}
		inFlight = a_recording.finished;
		return Progress::kDone;
	}

	std::expected<Readback, std::string> Readback::Create(const Surface& a_surface)
	{
		D3D11_TEXTURE2D_DESC desc{};
		a_surface.Texture()->GetDesc(&desc);
		desc.Usage = D3D11_USAGE_STAGING;
		desc.BindFlags = 0;
		desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
		detail::ComPtr<ID3D11Device> device;
		a_surface.Texture()->GetDevice(&device);
		Readback      result;
		detail::Steps step;
		if (step(device->CreateTexture2D(&desc, nullptr, result.staging.Put()), "Readback texture").Failed()) {
			return std::unexpected(step.error);
		}
		result.width = a_surface.Width();
		result.height = a_surface.Height();
		result.format = a_surface.ColourFormat();
		return result;
	}

	bool Readback::Copy(ID3D11DeviceContext* a_context, const Surface& a_surface)
	{
		if (!a_context || !staging || a_surface.Width() != width || a_surface.Height() != height || a_surface.ColourFormat() != format ||
		    !detail::OnDevice(staging.Get(), a_surface.Texture())) {
			return false;
		}
		a_context->CopyResource(staging.Get(), a_surface.Texture());
		return true;
	}

	Progress Readback::TryRead(ID3D11DeviceContext* a_immediate, Image& a_out) { return Map(a_immediate, a_out, false); }
	Progress Readback::Read(ID3D11DeviceContext* a_immediate, Image& a_out) { return Map(a_immediate, a_out, true); }

	Progress Readback::Map(ID3D11DeviceContext* a_immediate, Image& a_out, bool a_wait)
	{
		if (!a_immediate || !staging) {
			return Progress::kFailed;
		}
		D3D11_MAPPED_SUBRESOURCE mapped{};
		const auto               result = a_immediate->Map(staging.Get(), 0, D3D11_MAP_READ, a_wait ? 0u : D3D11_MAP_FLAG_DO_NOT_WAIT, &mapped);
		if (result == DXGI_ERROR_WAS_STILL_DRAWING) {
			return Progress::kBusy;
		}
		if (FAILED(result)) {
			return Progress::kFailed;
		}
		// Also when the image can't be allocated: left mapped, the next picture read is a stale one.
		struct Mapping
		{
			~Mapping() { context->Unmap(texture, 0); }

			// members
			ID3D11DeviceContext* context;
			ID3D11Texture2D*     texture;
		};
		const Mapping mapping{ a_immediate, staging.Get() };
		a_out.width = width;
		a_out.height = height;
		a_out.rgba.resize(static_cast<std::size_t>(width) * height * 4);
		for (std::uint32_t y = 0; y < height; ++y) {
			auto* row = a_out.rgba.data() + static_cast<std::size_t>(y) * width * 4;
			std::memcpy(row, static_cast<const std::uint8_t*>(mapped.pData) + static_cast<std::size_t>(y) * mapped.RowPitch, static_cast<std::size_t>(width) * 4);
			if (format == Format::kBGRA8) {
				for (std::uint32_t x = 0; x < width; ++x) {
					std::swap(row[x * 4], row[x * 4 + 2]);
				}
			}
		}
		return Progress::kDone;
	}
}
