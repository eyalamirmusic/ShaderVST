# ShaderVST

An audio visualizer that runs as a plugin in your DAW and as an app of its own,
drawn entirely on the GPU. It is written in C++20 on
[eacp](https://github.com/eyalamirmusic/eacp), so every shader is a C++ struct,
emitted as Metal, HLSL or GLSL from one source.

**This is an early project.** What builds today is the shell: a plugin that
passes audio through untouched, and a window with one animated placeholder
shader that does not react to sound yet.

## Planned

- A spectrum analysis computed on the GPU, feeding every visualization.
- Several visualizations to choose from, each with its own controls.
- 3D scenes modelled in Blender and rendered with
  [eacpmodels](https://github.com/eyalamirmusic/eacpmodels), photorealistic
  ones among them.

## Supported platforms

| Platform | Standalone | VST3 | AU | CLAP |
| -------- | ---------- | ---- | -- | ---- |
| macOS    | yes        | yes  | yes | yes |
| Windows  | yes        | yes  | no | yes  |
| Linux    | yes        | yes  | no | yes  |

macOS 11 is the oldest supported version. Windows has not been tried yet.

## Building

CMake 3.31 or newer, Ninja and a C++20 compiler. The dependencies are fetched
when CMake configures.

```bash
cmake -G Ninja -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
```

Without a GPU, set `SHADERVST_SKIP_MODELLED_SCENES=1` to leave out the slowest tests.

On Linux, install the packages listed in
[the build workflow](.github/workflows/build.yml) first.

The plug-ins are built in `build/VST3`, `build/AU` and `build/CLAP`. Pass
`-DMAKEASOUND_INSTALL_PLUGINS=ON` to have every build copy them into your
plug-in folders too.

Other options:

- `SHADERVST_ENABLE_APPS`: build the plugin and the standalone app.
- `SHADERVST_ENABLE_TESTS`: build the tests.

Both default to on, unless ShaderVST is part of another project.

## Repository layout

```
Lib/ShaderVST/    The visualizer's libraries
Apps/Visualizer/  The plugin and the standalone app
Tests/            Unit tests
Assets/           Models, and their Blender sources in Assets/src
Docs/             Documentation
CMake/            Build helpers
```

## Built with

- [eacp](https://github.com/eyalamirmusic/eacp): windows, views and the GPU.
- [MakeASound](https://github.com/eyalamirmusic/MakeASound): audio and the
  plugin formats.
- [eacpmodels](https://github.com/eyalamirmusic/eacpmodels): glTF models and
  physically based rendering.

## Contributing

Issues, patches and experiments are welcome.

## License

MIT. See [LICENSE](LICENSE).
