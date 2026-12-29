# CLAUDE.md

Guidance for Claude Code (claude.ai/code) when working in this repository.

ShaderVST is an audio visualizer, as a plugin (VST3, AU, CLAP) and a standalone
app, on three libraries fetched through CPM and never edited here:

- [eacp](https://github.com/eyalamirmusic/eacp) (`develop`): windows, views, the
  GPU and shaders written as C++ structs.
- [MakeASound](https://github.com/eyalamirmusic/MakeASound) (`develop`): audio,
  the plugin formats and GPU spectrum analysis.
- [eacpmodels](https://github.com/eyalamirmusic/eacpmodels) (`main`): glTF
  models and the PBR renderer.

## Hard rules

- Never commit or push without the user's explicit permission in the current
  conversation.
- Never credit Claude in commits, pull requests or files.
  `git config core.hooksPath .githooks` turns on the hooks that refuse it.
- Never configure, build or test on the MacBook. Use `studio` (macOS), `linux`
  and `win` over ssh, each command under `box run`.
- Never modify the dependencies' checkouts. A shader taken from MakeASound's
  Visualizer is copied here and changed here.
- `process()` runs on the audio thread: no allocation, no locks, no GPU calls.
- Only one copy of eacp may be resolved: the root `CMakeLists.txt` finds eacp
  before MakeASound and EACPModels, all under the CPM name `eacp`.

## Build and test

```bash
cmake -G Ninja -B build -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build
ctest --test-dir build --output-on-failure --no-tests=error
```

On a build box, with the checkout and the CPM cache already there:

```bash
ssh studio 'cd Code/ShaderVST && export CPM_SOURCE_CACHE=$HOME/Code/ShaderVST-cpm &&
    box run --wait 900 -- cmake --build build'
```

- `ctest` passes for a suite that was never built: NanoTest registers a
  placeholder until the executable exists. Check that the build succeeded first.
- CPM never refreshes a branch it has cached. To pick up a dependency's newer
  commits, delete its folder in the CPM cache and configure again.
- `-DCPM_eacp_SOURCE=$HOME/Code/eacp` (or `CPM_MakeASound_SOURCE`,
  `CPM_EACPModels_SOURCE`) builds against a local checkout.

## Targets

- `shadervst-visualizer`: the plugin and its editor as a static library, which
  the tests link.
- `ShaderVST`: the plugin's core, with `ShaderVST-Standalone`, `ShaderVST-VST3`,
  `ShaderVST-AU` (macOS) and `ShaderVST-CLAP` on it.
- `ShaderVSTSnapshot`: draws a scene to a PNG, without a window or a host.
- `ShaderVSTModelSnapshot`: draws and times a model alone, without its scene.
- `shadervst-scenes-shaders`: the one tool that compiles every shader at build time,
  for `shadervst-scenes` to embed.
- `ShaderVSTPluginTests`, and a suite per library, such as `ShaderVSTRenderTests`,
  which covers every scene. `ShaderVSTPrecompiledShaderTests` fails for a shader that
  is missing from its `EACP_SHADER_SET()` and so compiles at run time.

The app is in `build/Apps/Visualizer`, the plug-ins in `build/VST3`, `build/AU`
and `build/CLAP`, and the snapshot tools in `build/Apps/Snapshot` and
`build/Apps/ModelSnapshot`.

## Snapshots

Look at every change to a picture, on the box under `box run`:

```bash
build/Apps/Snapshot/ShaderVSTSnapshot hifi out.png 4 1280 720 --set quality=Low
build/Apps/ModelSnapshot/ShaderVSTModelSnapshot HiFi out.png --pose 1
```

The first plays synthetic stereo music for that many seconds, or `--wav file.wav`.
`--list` prints every scene, control and palette, and
`--movie take.shadervst out.mp4 [width height fps]` renders a recorded performance.

## Layout

- `Lib/ShaderVST/<Module>`: a subfolder with a `CMakeLists.txt` is added
  automatically. Name its target `shadervst-<module>`.
  - `Analysis`: the spectrum, waveform and onsets, on the GPU.
  - `Controls`: what a knob is, and its values.
  - `Render`: `Scene`, `Renderer`, the palettes, the shared look and `Loudness`.
  - `Scenes`: a folder per visualization, and the registry made from
    `SceneList.inc`.
  - `Models`: `ModelStage`, which moves and draws the embedded `.glb` files.
  - `Performance`: records the audio and every control over time to a `.shadervst`
    file, and reads it back.
- `Apps/Visualizer`: the plugin, its parameters, editor and audio feed, and
  `VisualizerModule` (`describeModule()`). Included as `<Visualizer/...>`. Also
  the recordings and the movies rendered from them.
- `Apps/Snapshot` and `Apps/ModelSnapshot`: the snapshot tools.
- `Tests`: the plugin's suite; `Tests/<Module>/CMakeLists.txt` adds a library's.
- `Assets`: exported models, with their Blender sources in `Assets/src`.
- `CMake`: CPM and one find module per dependency.

## Parameters

- `VisualizerParams` makes every host parameter from the scene registry and the
  shared controls, so a scene's knobs are declared only in its scene.
- Ids (`scene`, `palette`, `look.<id>`, `analysis.<id>`, `<scene id>.<id>`) are
  saved in sessions: never change one after a release.
- Never change the order of `SceneList.inc` after a release. Sessions save the
  scene by its id, but a host automates it by its place in the list.

## Code style

- C++20, RAII, `auto` for variables but not for functions.
- `.clang-format`: Allman braces, 85 columns, 4 spaces. Run it on every edited
  C++ file.
- Name things instead of commenting them. A comment says only what a caller
  could not guess: threads, lifetime, units, call order.
- Gate on eacp's `EACP_HAS_*` variables, never on a platform check.
- A static library calls `set_default_target_setting(<target>)`.

## Docs index

Put detail in `Docs/` rather than in this file, which stays under 10 KB, and list
each file here:

- Read `Docs/AddingAScene.md` when adding or changing a visualization, its controls
  or its shaders, and for `ShaderVSTSnapshot`, which draws one to a PNG.
- Read `Docs/Recording.md` when working on recordings, their file format or the movies
  made from them.
