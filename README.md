# skyrim-render-core

An offscreen Direct3D 11 model renderer for SKSE plugins: thumbnails, previews and live 3D
views. It is compiled into each plugin, so players install nothing extra, and it is not tied
to a UI: the result is a texture for ImGui, Scaleform or a file.

> **Status: scaffold.** Data types and camera framing exist. Nothing is drawn yet. The
> planned interface is in [docs/INTERFACE.md](docs/INTERFACE.md).

| Part | Contents | Needs |
|---|---|---|
| `render::core` | mesh, material, camera; later device, shaders, output | Direct3D 11 |
| game layer | engine objects → core types | your CommonLib |

## Use

With vcpkg (until a registry exists, `ports/` is an overlay), add `skyrim-render-core` to your
`vcpkg.json`, then:

```cmake
find_package(skyrim-render-core CONFIG REQUIRED)
target_link_libraries(${PROJECT_NAME} PRIVATE render::core)
render_core_add_game_layer(${PROJECT_NAME} COMMONLIB CommonLibSSE)  # optional
```

`COMMONLIB` is the name of the CommonLib target in your project. The game layer ships as
source and is compiled against it, so there is never a second CommonLib.

To work on the library from inside a plugin, or to use it as a submodule, replace
`find_package` with `add_subdirectory(<checkout>)`. The targets and the function are the same;
`tests/consumer` shows both.

## Build and test

```
cmake --preset default
cmake --build --preset default
ctest --preset default
```

## License

GPL-3.0, see [LICENSE](LICENSE).
