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
- `ShaderVSTPluginTests`: the plugin's tests.

The app is in `build/Apps/Visualizer`, the plug-ins in `build/VST3`, `build/AU`
and `build/CLAP`.

## Layout

- `Lib/ShaderVST/<Module>`: `Analysis`, `Render`, `Scenes` and `Controls`. A
  subfolder with a `CMakeLists.txt` is added automatically. Name its target
  `shadervst-<module>`.
- `Apps/Visualizer`: `VisualizerPlugin`, `VisualizerEditor`, `VisualizerModule`
  (`describeModule()`) and `PlaceholderView`, the shader drawn until there are
  scenes. Included as `<Visualizer/...>`.
- `Tests`: the plugin's suite; `Tests/<Module>/CMakeLists.txt` adds a library's.
- `Assets`: exported models, with their Blender sources in `Assets/src`.
- `CMake`: CPM and one find module per dependency.

## Code style

- C++20, RAII, `auto` for variables but not for functions.
- `.clang-format`: Allman braces, 85 columns, 4 spaces. Run it on every edited
  C++ file.
- Name things instead of commenting them. A comment says only what a caller
  could not guess: threads, lifetime, units, call order.
- Gate on eacp's `EACP_HAS_*` variables, never on a platform check.
- A static library calls `set_default_target_setting(<target>)`.

## Docs index

`Docs/` is empty so far. List each file here as "read X when working on Y", and
put detail there rather than in this file, which stays under 10 KB.
