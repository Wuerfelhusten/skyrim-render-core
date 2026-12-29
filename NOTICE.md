# Origins

skyrim-render-core is licensed under GPL-3.0 ([LICENSE](LICENSE)) with the additional
permissions in [EXCEPTIONS.md](EXCEPTIONS.md).

- **FUCK** by Fuzzles, GPL-3.0-or-later with the same exceptions,
  <https://github.com/Fuzzlesz/FUCK>: the renderer this library started from. Shader, lighting,
  materials, mesh extraction and framing are based on commit `cb57ba18`, split up and changed
  since December 2026.
- **Fitting Room** by Mern (maartenharms), GPL-3.0,
  <https://github.com/maartenharms/fitting-room>: origin of parts of FUCK's renderer, among
  them the studio light and the backdrop. Fitting Room itself is published without the
  exceptions; Mern agreed on 2026-12-23, in a Discord message to Wuerfelhusten, that they also
  cover these parts.
- **OpenRaceMenu** by Wuerfelhusten, GPL-3.0-or-later: recording without waiting for the GPU,
  resolving on the GPU, private devices, capture with a time budget, texture output, skinning
  rules and recomputed normals.
- **PGPatcher** by hakasapl, GPL-3.0, <https://github.com/hakasapl/PGPatcher>: how a complex
  material's mask is told apart from a plain one.
- **Community Shaders**, GPL-3.0, <https://github.com/doodlum/skyrim-community-shaders>: the
  layout of the True PBR material, and what the channels of its textures mean. Finding that
  material by its class name follows Fitting Room.
