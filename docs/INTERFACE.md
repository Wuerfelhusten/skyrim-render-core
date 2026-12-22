# Interface

The headers in [include/render](../include/render) are the reference. This page has what
applies to all of them.

| Header | For |
|---|---|
| [Mesh.h](../include/render/Mesh.h) | vertices, materials, geometry and its upload |
| [Camera.h](../include/render/Camera.h) | bounds, camera, framing, light |
| [Renderer.h](../include/render/Renderer.h) | surfaces, scenes, drawing, state guard |
| [Async.h](../include/render/Async.h) | recording, submitting, reading back |
| [Device.h](../include/render/Device.h) | a device apart from the game's |
| [Save.h](../include/render/Save.h) | PNG and BC7 files (`render::images`) |
| [Shape.h](../include/render/Shape.h) | a game shape as plain bytes |
| [Decode.h](../include/render/Decode.h) | from such a shape to geometry and material |
| [Ref.h](../include/render/Ref.h) | owning COM pointer |
| [game/Capture.h](../game/include/render/game/Capture.h) | copies a model of the game into such shapes |
| [game/Game.h](../game/include/render/game/Game.h) | the game's device, context and renderer lock |

## Ground rules

- **No UI.** The result is a D3D11 texture. ImGui shows its view, Scaleform a texture it is
  copied into, a tool saves it.
- **The caller chooses the device.** The same code runs on a private device in a worker, on a
  deferred context of the game's device, and on the render thread.
- **Drawing never waits for the GPU.** What does wait says so in its comment.
- **Two layers.** `render::core` knows neither CommonLib nor the game. The game layer reads
  engine objects into core types and is compiled against each project's own CommonLib.
- **No Windows or D3D header in public headers.** CommonLib refuses to be included after
  `windows.h`, so D3D types are only forward-declared, and `Ref` works with that.

## Conventions

| | |
|---|---|
| Space | right-handed, +Y front, +Z up, already posed |
| Angles | degrees; yaw 0 sees the front, positive pitch looks down |
| Framing | by the bounding sphere, so turning never changes the size |
| Matrices | row vectors |
| Pictures | 8 bits a channel, straight alpha |
| Ownership | `Ref` shares: a mesh keeps its buffers and textures alive |
| Devices | everything belongs to the device it was made on |
| Errors | `std::expected` with a text where the reason matters, `std::optional` or `bool` where there is only one, `bool` or `Progress` when drawing |

## Open questions

1. **ABI or source only?** Source only for now: structs may change between versions. A plugin
   API such as FUCK's `MeshDraw`, with its `size` field, converts at its edge.
2. **Paint previews** lay a texture on a skin colour. A shading mode of its own, or prepared
   by the caller?
