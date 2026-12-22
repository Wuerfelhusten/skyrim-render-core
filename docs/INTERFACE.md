# Interface draft

Status: proposal. `Vertex`, `Mesh`, `Material`, `Camera` and `Frame` exist as headers.
Everything under "Planned" has no code yet.

## Ground rules

- **No UI.** The result is a D3D11 texture. ImGui shows its view as an `ImTextureID`,
  Scaleform gets it through `img://`, a tool saves it.
- **No device of its own choice.** The caller passes device and context. The same code runs
  on a private device in a worker, on a deferred context of the game's device, and on the
  render thread.
- **Never waits for the GPU while drawing.** Readback is a separate, explicit call.
- **Two layers.** `render::core` knows neither CommonLib nor the game. The game layer reads
  engine objects into core types and is compiled against each project's own CommonLib.

- **No Windows header in public headers.** CommonLib refuses to be included after one, so D3D
  types are only forward-declared.

## Conventions

| | |
|---|---|
| Space | right-handed, +Y front, +Z up, already posed |
| Vertex | position, UV, normal, RGBA colour: 48 bytes |
| Yaw / pitch | degrees; yaw 0 sees the front, positive pitch looks down |
| Framing | bounding sphere, so turning never changes the size |
| Views, buffers | borrowed, and belong to the device they are drawn on |

## Planned

```cpp
// Colour + depth, supersampled, with a full-size resolved texture.
class Surface
{
public:
	Surface(ID3D11Device* a_device, std::uint32_t a_width, std::uint32_t a_height, std::uint32_t a_supersample);
	ID3D11ShaderResourceView* View() const;  // straight alpha
	ID3D11Texture2D*          Texture() const;
};

struct Draw
{
	Mesh                mesh;
	Material            material;
	DirectX::XMFLOAT4X4 world;
};

// Shaders and states of one device. Record() takes an immediate or a deferred context.
class Renderer
{
public:
	explicit Renderer(ID3D11Device* a_device);
	void Record(ID3D11DeviceContext* a_context, Surface& a_surface, std::span<const Draw> a_draws, const View& a_view, const Light& a_light);
};

// Blocks until the GPU is done; for files, never for a live view.
Image Read(ID3D11DeviceContext* a_context, const Surface& a_surface);
```

## Open questions

1. **ABI or source only?** Planned as source only: structs may change between versions, and
   a plugin API such as FUCK's `MeshDraw` (with its `size` field) converts at its edge.
2. **Light:** one fixed studio light, or a struct with key, fill, rim and ambient? OpenRM's
   thumbnails and preset preview look different today.
3. **Tone mapping:** part of `Record()` or an optional pass? Colour swatches must stay exact.
4. **Paint previews** lay a texture on a skin colour. An extra `Shading` or prepared by the
   caller?
5. **State on the game's immediate context:** who saves and restores it?
