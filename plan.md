# ShaderVST plan

Last updated: 2026-12-27. Read `CLAUDE.md` first, then `Docs/AddingAScene.md`.

## Goal

An audio visualizer, as a plugin (VST3, AU, CLAP) and standalone app, based on the idea of
MakeASound's Visualizer: a GPU FFT, many visualizations, and knobs specific to each one,
including Blender-modelled scenes of which at least two are photorealistic. MIT, in eacp's
style. MakeASound, eacp and eacpmodels are dependencies and are never modified here; shaders
taken from MakeASound are copied and changed in this repo.

## Where we are

- Public repo: https://github.com/eyalamirmusic/ShaderVST. `main` has one commit, the skeleton;
  its GitHub build passed on macOS, Windows and Linux.
- Everything since is **staged, neither committed nor pushed** (about 185 files), waiting for review.
  Nothing is unfinished.
- Full build and test run on 2026-12-27: 23/23 suites on `studio` (Metal), 22/22 on `linux` (Vulkan; no
  AU there), 18/18 on `win` (MSVC, D3D12). The last edits, which only clear compiler warnings, came after
  the `studio` and `win` runs and were tested on `linux` alone.
- No agents or jobs are running. `Code/ShaderVST` on `studio` and `linux` holds the source with its `build`,
  and `Code/ShaderVST-cpm` the dependency cache. Nothing is left on `win`.

## Done

- **Analysis** (`Lib/ShaderVST/Analysis`): own copy of the GPU analyzer with a 16384-point FFT for
  the bass beside the 4096 one, tilt, peak hold, stereo levels and waveform, and onset and beat data.
- **Controls, Render**: per-scene controls, 12 palettes, shared look and analysis controls,
  bloom and tone mapping, CPU loudness (with left/right) and 32 band levels for model scenes.
- **Models**: `ModelStage` draws embedded `.glb` files through eacpmodels' PBR renderer.
- **Scenes**: Spectrum, Radial, Liquid, Terrain, Galaxy (from MakeASound, improved); Oscilloscope,
  Kaleidoscope, Ink, Tunnel (new); HiFi, NeonAlley, Kinetic (Blender models, sources in
  `Assets/src`).
- **Plugin** (`Apps/Visualizer`): scene and palette pickers, knobs per scene, Look and Analysis
  tabs, Randomize and Reset, host automation, state saved by id.
- **Tools**: `ShaderVSTSnapshot` (pictures, `--wav`, `--list`, `--benchmark`) and
  `ShaderVSTModelSnapshot`.
- **Galaxy beats** (2026-12-27): beats hit harder. Its agent was stopped before a last look at the
  pictures around a beat: check them live.
- **Windows** (2026-12-27): MSVC warning fixes, and the GitHub test time limit raised from 120 to 600 s,
  because Render and ModelStage went over it in one run on software D3D12.
- **Binary size** (2026-12-27): a stripped Release build on linux is about 45 MB each for CLAP, VST3 and
  standalone (the development CLAP is 170 MB). 25.7 MB of it is the models.
- **Loading freeze** (2026-12-27): models load in steps on a message-thread timer. Longest step on linux at
  720p: `hifi` 25-28 ms (was 442), `kinetic` 29-32 (was 337), `neon-alley` 39-44 (was 289 on studio).
- **Scene memory** (2026-12-27): only the shown scene and the one before it are kept. After all 12 scenes on
  studio at 720p, Low: 1257 MB instead of 2909, of which GPU 284 instead of 1303. Peak 2509 MB, at
  `neon-alley` while `hifi` is kept.
- **Picture fixes** (2026-12-27): Kaleidoscope's symmetry matches its mirrors; Radial stays readable with
  several controls at maximum; Terrain has rounded ridges instead of needles; Tunnel is black and white in
  the Mono palette; Oscilloscope starts in Circle.

## GPU time

Median ms per frame, whole frame. Linux is an M1 Max at 1280x720, studio an M4 Max at 1920x1080
(2026-12-27, default quality, which is Low for the model scenes).

| Scene | linux 720p | studio 1080p |
|---|---|---|
| spectrum | 2.5 | 0.7 |
| radial | 3.0 | 0.8 |
| liquid | 7.6-8.4 | 2.1 |
| terrain | 5.2 | 1.3 |
| oscilloscope | 2.6 | 0.7 |
| kaleidoscope | 3.2 | 0.9 |
| ink | 3.8 | 0.9 |
| galaxy | 3.8 | 1.2 |
| tunnel | 7.5 (6.5 before its Mono fix, cause not established) | 2.5 |
| hifi | 10.1 (13.8 at 1080p) | 3.9 (high: 13.5) |
| neon-alley | not measured | 2.9 (high: 12.2) |
| kinetic | 11.1 (14.1 at 1080p) | 2.9 (high not measured since its fix) |

## Next steps

1. **Review and commit**, then push and check the GitHub build. Needs the user's go-ahead.
2. **Watch it live** (user). Everything was judged from still pictures and synthetic music. Run the
   standalone with real music and check motion, shimmer, beat response, the default tilt (4 dB/octave),
   Galaxy around a beat, and Terrain's height on chords (`lift` in `getRidge()` lowers it). Also change
   NeonAlley's quality and switch scenes twice quickly: it should not stall, and no test covers it.
3. **Try it in real hosts** (user): Logic, Live, Reaper or similar. The AU was never installed on
   `studio`. Over ssh `auval` lists no third-party AU at all, so check in Terminal on its desktop:
   `cp -R ~/Code/ShaderVST/build/AU/ShaderVST.component ~/Library/Audio/Plug-Ins/Components/ &&
   auval -a | grep -v appl`
4. **Picture fixes** for HiFi, Kinetic and NeonAlley (see Open problems).
5. **Slow first opening of a scene.** On Windows eacpmodels does not precompile the shader variants our
   models use, so they compile while the app runs, 1-2 s each: `hifi` needed seven, about 10 s. On studio
   the 2D scenes also had a long frame when first run after a build: `ink` 695 ms, `liquid` 426, `terrain`
   134, `oscilloscope` 117; not on the next run. See what can be done from this repo.
6. **README**: rewrite for what now exists, with pictures of the scenes.
7. **For eacpmodels**, if wanted: a public `Renderer` setting that captures the reflection probe in steps
   (`ProbeCapture::inSteps` exists inside), which would split `neon-alley`'s 40 ms loading step, and
   precompiled shader variants (step 5).

## Decide before the first release

These are stored by hosts, so changing them later breaks users' sessions:

- Name: "VST" is a trademark of Steinberg.
- Bundle id `com.eyalamir.shadervst`, manufacturer code `EyAm`, plugin code `ShVz`.
- The order in `Scenes/SceneList.inc`: hosts automate the scene by its place in the list. The present
  order is just the order in which scenes were finished. Scenes added after a release also need a higher
  AU `versionHint`; `SceneInfo` has no field for that yet.

## Open problems

- `Render/everySceneShowsSound` failed once for Kinetic on studio, before the readiness signal was added.
  The cause was never found. It has not come back: three more runs passed on 2026-12-27, after the
  loading change.
- Closing the editor still waits for a running model import.
- Windows: the real-time allocation tests don't run there (`EACP_HAS_ALLOCATION_CHECKS` is off). A clean
  build spends 6-7 minutes on eacpmodels' shaders; `-DEACP_PRECOMPILE_SHADER_BACKENDS=dxil` may help and
  is untried. `EditorTests.cpp` warns about `getenv`.
- Standalone: the user must pick an audio input by hand, and there is no file player (MakeASound
  opens output only and has no player).
- Not exercised: device loss and restore, the message shown without a GPU, changing quality while running.
- Kinetic: the floor does not reflect the spheres, the doorway is too bright, and High has no ray
  tracing.
- HiFi: cone movement is barely visible from the Hero camera; there is no depth of field, because
  `ModelStage::getDrawnScene()` ignores its result.
- NeonAlley: resting glow at 0 is almost black in silence.
- Terrain: notes around 5 kHz make only a low ridge at the default sharpness.
- Kaleidoscope: slightly jagged facet edges at 16 mirrors.

## Working notes

- Build only on the boxes, under `box run`; `studio` is shared and its queue can take over 20 minutes.
- Sync with `rsync -rlpc --exclude /.git --exclude '/build*'`: without `-t`, changed files get a new time
  and are rebuilt. An unanchored `build*` also drops `.github/workflows/build.yml`.
- `ctest` passes for suites that were never built, so check the build's exit code first.
- Models load on a message-thread timer: a test or tool that waits for one must use
  `Threads::runEventLoopUntil`, as `Time::waitUntil` blocks the loading it waits for.
- "Session open refused by peer" from ssh: add `-o ControlPath=none`.
- Eight agents each making a full build on `linux` at once overloaded it. Share one build instead.
- Stopping an agent does not stop its jobs on a box: end those there too.
