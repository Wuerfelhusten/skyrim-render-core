#include "Check.h"

#include "render/Device.h"

#include <d3d11.h>

#include <filesystem>
#include <format>
#include <string>
#include <wrl/client.h>

namespace
{
	using Microsoft::WRL::ComPtr;

	std::filesystem::path PathOf(HMODULE a_module)
	{
		wchar_t path[MAX_PATH]{};
		GetModuleFileNameW(a_module, path, MAX_PATH);
		return path;
	}

	// The file whose code runs behind the object.
	std::filesystem::path MadeBy(IUnknown* a_object)
	{
		HMODULE module = nullptr;
		GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, *reinterpret_cast<const wchar_t* const*>(a_object), &module);
		return PathOf(module);
	}

	std::filesystem::path SystemD3D()
	{
		wchar_t folder[MAX_PATH]{};
		GetSystemDirectoryW(folder, MAX_PATH);
		return std::filesystem::path(folder) / "d3d11.dll";
	}

	bool Same(const std::filesystem::path& a_a, const std::filesystem::path& a_b)
	{
		std::error_code error;
		return std::filesystem::equivalent(a_a, a_b, error) && !error;
	}

	void TestSoftware()
	{
		const auto device = render::PrivateDevice::Create(true);
		Require(device.has_value(), "software device");
		Check(device->software, "a software device says so");
		ComPtr<IDXGIDevice>  dxgi;
		ComPtr<IDXGIAdapter> adapter;
		DXGI_ADAPTER_DESC    desc{};
		Require(SUCCEEDED(device->device->QueryInterface(IID_PPV_ARGS(&dxgi))) && SUCCEEDED(dxgi->GetAdapter(&adapter)) && SUCCEEDED(adapter->GetDesc(&desc)), "adapter");
		Check(desc.VendorId == 0x1414, "and is one: its maker is Microsoft");
	}

	// Run by TestBesideProxy() from a folder with a d3d11.dll of its own.
	int BesideProxy()
	{
		ComPtr<ID3D11Device> imported;
		Require(SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &imported, nullptr, nullptr)), "device by the import");
		Check(Same(MadeBy(imported.Get()), PathOf(nullptr).replace_filename("d3d11.dll")), "the import finds the folder's own d3d11.dll");
		const auto device = render::PrivateDevice::Create(true);
		Require(device.has_value(), "device beside a proxy");
		Check(Same(MadeBy(device->device.Get()), SystemD3D()), "the private device comes from the system's d3d11.dll");
		return failures;
	}

	// ENB and ReShade put a d3d11.dll into the game's folder. A copy of the system's stands in for one.
	void TestBesideProxy()
	{
		const auto      self = PathOf(nullptr);
		const auto      folder = self.parent_path() / std::format("device_tests-{}", GetCurrentProcessId());
		std::error_code error;
		std::filesystem::create_directory(folder, error);
		Require(std::filesystem::copy_file(self, folder / self.filename(), error) && std::filesystem::copy_file(SystemD3D(), folder / "d3d11.dll", error), "folder with a d3d11.dll");
		STARTUPINFOW        startup{ sizeof(startup) };
		PROCESS_INFORMATION process{};
		std::wstring        command = std::format(L"\"{}\" beside-proxy", (folder / self.filename()).wstring());
		DWORD               code = ~0u;
		if (CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, 0, nullptr, folder.c_str(), &startup, &process)) {
			WaitForSingleObject(process.hProcess, INFINITE);
			GetExitCodeProcess(process.hProcess, &code);
			CloseHandle(process.hThread);
			CloseHandle(process.hProcess);
		}
		std::filesystem::remove_all(folder, error);
		Check(code == 0, "a private device beside a d3d11.dll in the game's folder");
	}
}

int main(int a_count, char** a_arguments)
{
	if (a_count > 1 && std::string_view(a_arguments[1]) == "beside-proxy") {
		return BesideProxy();
	}
	TestSoftware();
	TestBesideProxy();
	return Finish("device");
}
