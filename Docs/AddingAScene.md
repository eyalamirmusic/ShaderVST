# Adding a visualization

A visualization is a `Scene` in a folder of its own. `Scenes/Spectrum` is the worked
example.

## Steps

1. Create `Lib/ShaderVST/Scenes/<Name>/CMakeLists.txt`:

   ```cmake
   shadervst_add_scene(<Name> SOURCES <Name>Scene.cpp)
   ```

   `LIBRARIES some-library` links more, such as a model renderer.

2. In `<Name>Scene.cpp`, define the controls, the scene and its description:

   ```cpp
   constexpr auto speed = Control::slider("speed", "Speed", 0.f, 3.f, 1.f);
   constexpr Control controls[] = {speed};

   const SceneInfo& getNameScene()
   {
       static constexpr auto info = SceneInfo {.id = "name",
                                               .name = "Name",
                                               .category = "Abstract",
                                               .controls = controls,
                                               .create = makeScene<NameScene>};
       return info;
   }
   ```

   Everything but `get<Name>Scene()`, which is in `namespace ShaderVST`, belongs in
   an anonymous namespace.

3. **Last, once it compiles**, add `SHADERVST_SCENE(<Name>)` to
   `Lib/ShaderVST/Scenes/SceneList.inc`. It is the only shared file to touch. A line
   whose folder is missing breaks the link for everyone.

4. Look at it, then run the tests, which cover every scene in the list:

   ```bash
   box run --wait 7200 -- cmake --build build --target ShaderVSTSnapshot
   box run --wait 7200 -- build/Apps/Snapshot/ShaderVSTSnapshot name out.png 4 \
       --set speed=2 --set sensitivity=6 --palette sunset
   ```

   It plays synthetic stereo music, or a recording with `--wav file.wav`. `--silence`
   and `--then-silence 3` show the picture without sound, and `--list` prints every
   scene, control and palette.

## Controls

- `Control::slider`, `percent`, `integer`, `toggle` and `choice`, then `withUnit`,
  `withSkew` and `withDecimals`. Aim for 4 to 8.
- Read them each frame: `frame.controls.getFloat(speed)`, `getInt`, `getBool`,
  `getSwitch` (0 or 1, for a uniform) and `getChoice<MyEnum>`. They are clamped.
- An id is saved in sessions, so it never changes. It must be unique in its scene and
  differ from the shared ones, which a test checks. Do not add your own version of
  those either:
  - `Render/LookControls.h`, applied after the scene: `bloom`, `bloomThreshold`,
    `exposure`, `vignette` and `grain`.
  - `Render/AnalysisControls.h`, applied to the sound before it: `sensitivity`,
    `attack`, `release`, `tilt`, `range` and `peakHold`.
- For a speed, add up `frame.delta * speed` in a member. `frame.time * speed` jumps
  when the knob turns.
- The picture must stay finite with every control at either end; a test checks.

## Drawing

- Colours are linear light. Around 0.5 to 1 is bright, and above the bloom threshold
  (0.55) it glows. Leave tone mapping, gamma, vignette and grain to the renderer.
- Bind the analyzer's buffers once in `prepare()`, and build pipelines with
  `target.getPipeline()`.
- Set `shader.paletteColours = frame.paletteColours` in every `draw()`: the buffer
  changes with the palette. Colour by `getPaletteColour(paletteColours, position)`
  and never by a fixed hue.
- `<ShaderVST/Render/ShaderHelpers.h>` has the band and history sampling
  (`Shaders/Bands.h`), noise, signed distances, colour and the screen quad. For
  anything that stands for a range of bands, derive the shader from
  `BandShader<ShaderProgram>` (or `ComputeProgram`) and use its `sampleLoudestBand`:
  sampling the middle misses narrow peaks.
- `frame.pixelScale` is pixels per point. Multiply line widths and sizes by it.
- `Uniform<...>` members need `using namespace eacp::GPU` at namespace scope.
- Name the analyzer's type only as `Analyzer`, from `Render/Analyzer.h`.

## Sound on the GPU

Buffers of `Analyzer` (`Analysis/GPUSpectrumAnalyzer.h`), all of floats, with
`numBands`, `fftSize` and `numHistoryRows` from `getOptions()`. Levels are from 0 to 1.

| Buffer | Holds |
| --- | --- |
| `getLevels()`, `getPeaks()` | `numBands` levels of both channels together |
| `getStereoLevels()` | `numBands` left levels, then `numBands` right ones |
| `getHistory()` | `numHistoryRows` rows of `getLevels()`; read it with `sampleHistory` |
| `getWaveform()` | the channels' mean, `fftSize` samples, oldest first |
| `getStereoWaveform()` | the same samples as left and right pairs: `2 * i`, `2 * i + 1` |
| `getEnergies()` | mean levels, indexed by `Energy::low`, `mid`, `high` and `all` |
| `getOnsets()` | the kick and the beat, indexed by `Analyzer::OnsetValue` |

- Stereo: `sampleBands(stereoLevels, position, numBands)` reads the left channel, and
  with a last argument of `numBands` (as a `UInt`) the right one. Mono input fills both
  sides alike, so a scene must look right when they are equal.
- Onsets: `onsetPulse` jumps to 1 on a kick and decays within about half a second.
  Use it for anything that should hit on the kick, because the lowest bands lag behind.
- `onsetBeatPhase` runs from 0 to 1 over a beat and `onsetBeatSeconds` is its length.
  Both are 0 until a steady beat is found, so nothing may depend on them alone.
- `onsetAgeSeconds` counts from the last onset, up to 60: for a ring that expands after
  each kick.

## Sound on the CPU

`frame.loudness` has `low`, `mid`, `high` and `all` from 0 to 1, for moving a model or a
light, and `left` and `right`: `all` for each channel. Shaders read the analyzer's
buffers instead.

## Loading, and speed

- Load a model with `std::async` in `prepare()`, draw a plain frame until it is there,
  and never wait for it: the editor draws on the message thread. Override `isReady()`
  to say when, as `Scenes/HiFi` does. The picture fades in from then on, and the tests
  and `ShaderVSTSnapshot` wait for it before the music starts. Add its id to
  `Tests/Common/ModelledScenes.h`, which CI leaves out where it has no GPU.
- `ShaderVSTSnapshot --benchmark [scene-id...] [--size WxH] [--frames N]
  [--set scene.control=value]` prints each scene's GPU time, and its longest frame among
  the first 10: far above the median, it is a hitch when the scene is chosen. Run it
  twice: the driver keeps compiled shaders, so the first run's hitches are longer.

## Expensive shaders, and other renderers

- `SceneInfo::target`: `.multisampled = false` for a full-screen shader, and
  `.mostPixels` to draw an expensive one smaller.
- To record the whole picture with several passes or another library, override
  `render(frame, target, sceneFrame)` instead of `compute()` and `draw()`. The target
  is linear RGBA16Float with a depth buffer, multisampled unless turned off, and is
  not cleared for you.
