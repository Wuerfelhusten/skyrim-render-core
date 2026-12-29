# skyrim-render-core

An offscreen Direct3D 11 model renderer for SKSE plugins: thumbnails, previews and live 3D
views. Each plugin compiles it in, so players install nothing extra. It is not tied to a UI:
the result is a texture for ImGui or Scaleform, or a file.

It started as the model renderer of [FUCK](https://github.com/Fuzzlesz/FUCK), see
[NOTICE.md](NOTICE.md).

## What works

| Target | Contents | Needs |
|---|---|---|
| `render::core` | decoding of game shapes, camera, light, model shader, supersampled surfaces with alpha, private devices, recording and reading back without waiting, state guard | Direct3D 11 |
| `render::images` | PNG and BC7 `.dds` files | DirectXTex; vcpkg feature `images` |
| game layer | engine objects to core meshes and materials | your CommonLib |

The game layer ships as source and is compiled against your own CommonLib, so there is never a
second one. **It has not run in the game yet**, only its parts that need no game are tested.
Both CommonLib families work, and it finds out by itself which one it gets:

| CommonLib | One DLL runs on |
|---|---|
| [alandtse/CommonLibVR](https://github.com/alandtse/CommonLibVR), branch `ng` | SE, AE and VR, as you configure it |
| [powerof3/CommonLibSSE](https://github.com/powerof3/CommonLibSSE), branch `dev` | SE, or AE from 1.6.1130 with `SKYRIM_SUPPORT_AE`; no VR |

`render::core` and `render::images` need no CommonLib at all.

- `render::game::Capture` copies a model's data on the game thread, a bit each frame.
  `render::Decode`, in the core, turns the copy into geometry and materials on any thread.
- `render::game::Device()` and `Context()` return the game's device and context as the global
  `ID3D11Device` and `ID3D11DeviceContext`, which this library takes. Newer CommonLib versions
  return types of their own (`REX::W32::ID3D11Device`), which don't convert without a cast.
- `render::game::TryRendererLock` guards the immediate context outside the render thread.

## Use

Needs Visual Studio with C++23 (`std::expected`), CMake 3.25 or newer and x64.

### From vcpkg

**Not published yet**; until then use a checkout. The port will come from a private registry.
[docs/PUBLISHING.md](docs/PUBLISHING.md) describes it and the `vcpkg-configuration.json` your
project needs. Everyone who builds needs read access to both repositories. Then add the library
to your `vcpkg.json`, without `features` if you don't write files:

```json
"dependencies": [{ "name": "skyrim-render-core", "features": ["images"] }]
```

```cmake
find_package(skyrim-render-core CONFIG REQUIRED)
target_link_libraries(${PROJECT_NAME} PRIVATE render::core render::images)
render_core_add_game_layer(${PROJECT_NAME} COMMONLIB CommonLibSSE)  # optional
```

`COMMONLIB` takes the name of the CommonLib target in your project.

### From a checkout or a submodule

This is also the way to work on the library from inside a plugin.

```cmake
set(RENDER_CORE_IMAGES ON)  # optional, needs directxtex in your vcpkg.json
add_subdirectory(extern/skyrim-render-core)
```

instead of `find_package`; the rest stays the same. Tests and install rules are off in a
subdirectory.

`ports/` can also be used as a vcpkg overlay that builds the checkout it lies in. vcpkg looks
only at the port's own files, so after a change to the sources it **silently reuses the old
build** until the port or its version changes. Use it to test the packaging, not to develop.

## Example

Error handling is shortened: `value()` throws if a step failed. The functions are compiled in
[tests/consumer](tests/consumer).

A picture, on a device apart from the game's:

```cpp
#include <render/Async.h>
#include <render/Device.h>

render::Image Picture(const render::PrivateDevice& a_gpu, std::span<const render::Mesh> a_meshes)
{
	auto* const device = a_gpu.device.Get();
	auto* const context = a_gpu.context.Get();
	const auto  renderer = render::Renderer::Create(device).value();
	auto        surface = render::Surface::Create(device, 256, 256).value();
	auto        readback = render::Readback::Create(surface).value();

	const render::Camera camera{ .yaw = 25.0f, .pitch = 10.0f };
	const render::Scene  scene{
		 .meshes = a_meshes,
		 .view = render::Frame(render::BoundsOf(a_meshes).value(), camera),
		 .light = render::StudioLight(camera),
		 .transparent = true,
	};
	render::Image image;
	if (renderer.Draw(context, scene, surface) && readback.Copy(context, surface)) {
		(void)readback.Read(context, image);  // waits for the GPU: only on a private device
	}
	return image;
}
```

A private device comes from `render::PrivateDevice::Create()`, a mesh from vertices of your own
with `render::Geometry::Build()` and `render::Upload()`, or from an object of the game:

```cpp
#include <render/game/Capture.h>

std::vector<render::Mesh> TakeMeshes(render::game::Capture& a_capture)  // once a frame, on the game thread
{
	std::vector<render::Mesh> meshes;
	if (a_capture.Step() == render::Progress::kDone) {
		for (const auto& shape : a_capture.Take()) {
			if (const auto decoded = render::Decode(shape)) {
				if (auto mesh = render::Upload(render::game::Device(), *decoded)) {
					meshes.push_back(std::move(*mesh));
				}
			}
		}
	}
	return meshes;
}
```

These meshes belong to the game's device: draw them with the live view below, not with
`Picture()`. [tests/plugin/main.cpp](tests/plugin/main.cpp) does the whole way from a model of
the game to a file. `Decoded::texturesPending` and `DecodeError::texturesPending` say that the
game is still loading a texture; capture again a little later, but not forever.

With `render::images`, the picture becomes files:

```cpp
render::WriteFile(folder / "model.png", render::EncodePNG(image).value()).value();
render::WriteFile(folder / "model.dds", render::EncodeBC7(image).value()).value();
```

In a live view on the game's device nothing may wait. Record on any thread, submit on the
render thread, and show the surface:

```cpp
// Any thread
auto recorder = render::Recorder::Create(device).value();
renderer.Draw(recorder.Context(), scene, surface);
const auto recording = recorder.Finish().value();

// Render thread, once a frame until it is accepted
render::Submitter submitter;  // keep it: it knows what the GPU still works on
const bool submitted = submitter.TrySubmit(immediate, recording) == render::Progress::kDone;

// Every frame
ImGui::Image(reinterpret_cast<ImTextureID>(surface.View()), size);
```

`Surface::CopyTo()` puts the picture into a texture that Scaleform shows. To draw straight on
the game's immediate context, wrap `Draw()` in a `render::StateGuard`.

## Known limits

- Unskinned shapes whose vertices the game keeps on the GPU only are left out and reported.
- Model space normals are turned by one rotation per mesh. On a posed body, whose limbs turn
  by themselves, their light is only approximately right.
- True PBR materials are recognised by the layout Community Shaders gave them as of August 2026.
  If that changes, they are drawn as ordinary ones.
- The shadow of the key light is off unless `Light::shadow` asks for it, and needs meshes with bounds.
- Decals have no depth bias yet, so a shape that lies exactly on another one may flicker.
- Textures and buffers belong to one device. The game's can't be drawn on a private device, and
  `Upload()` doesn't check, as a plugin that wraps the device makes the game's own look foreign.
- A BC7 file needs a width and height that are multiples of 4, and has no mips.
- Only static libraries, for Windows on x64.

## Development

With `VCPKG_ROOT` set:

```
cmake --preset default
cmake --build --preset default
ctest --preset default
```

This builds in `build/`. For another folder or generator, add a preset that inherits `base` to
`CMakeUserPresets.json`, which git ignores.

[tests/consumer](tests/consumer) is a project of its own that uses the library as a plugin
does. It takes the package, or the checkout in `RENDER_CORE_SOURCE_DIR`; with
`COMMONLIB_SOURCE_DIR` it also compiles the headers and the game layer against that CommonLib.
Before a release, and after every change to the game layer, build all four:

| `COMMONLIB_SOURCE_DIR` | Option | Compiles for |
|---|---|---|
| alandtse's | | AE |
| alandtse's | `COMMONLIB_ALL_RUNTIMES=ON` | SE, AE and VR in one |
| powerof3's | | SE |
| powerof3's | `SKYRIM_SUPPORT_AE=ON` | AE |

What differs between the two is in [game/src/Compat.h](game/src/Compat.h), and only there.
Last checked with powerof3's commit `d14ec16`.

[tests/plugin](tests/plugin) is an SKSE plugin that tries it in the game: F10 renders the
reference selected in the console, or the player, to `Data/SKSE/Plugins/RenderCoreTest`.

[docs/INTERFACE.md](docs/INTERFACE.md) has the ground rules and conventions.

## Licence

GPL-3.0 ([LICENSE](LICENSE)) with additional permissions in [EXCEPTIONS.md](EXCEPTIONS.md),
which allow linking with the game and with modding libraries. Origins and
permissions are in [NOTICE.md](NOTICE.md).
