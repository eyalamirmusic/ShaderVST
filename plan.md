# ShaderVST plan

Last updated: 2026-12-30. Holds only what is left to do. Read `CLAUDE.md` first, then
`Docs/AddingAScene.md` and `Docs/Recording.md`.

## Goal

An audio visualizer, as a plugin (VST3, AU, CLAP) and standalone app, based on the idea of
MakeASound's Visualizer: a GPU FFT, many visualizations, and knobs specific to each one,
including Blender-modelled scenes of which at least two are photorealistic. MIT, in eacp's
style. MakeASound, eacp and eacpmodels are dependencies and are never modified here; shaders
taken from MakeASound are copied and changed in this repo.

## Next steps

1. **Colours of normal movies made on a Mac** (eacp). H.264 movies carry no colour tag there, so
   players guess and colours can shift: by up to 11 of 255 when read back, and by 1 in a trial with a
   BT.709 tag. The transparent HEVC movies already have the tag. Add it to H.264 in eacp's
   `Encoder-Apple.mm`; it changes how existing exports look.
2. **Try movie export by hand** (user). No test covers dragging a finished movie into a DAW and Finder,
   or opening a transparent `.mov` in a video editor.
3. **Watch it live** (user). Everything was judged from still pictures and synthetic music. Run the
   standalone with real music and check motion, shimmer, beat response, the default tilt (4 dB/octave),
   Galaxy around a beat, and Terrain's height on chords (`lift` in `getRidge()` lowers it). Also change
   NeonAlley's quality and switch scenes twice quickly: it should not stall, and no test covers it.
4. **Try it in real hosts** (user): Logic, Live, Reaper or similar. The AU was never installed on
   `studio`. Over ssh `auval` lists no third-party AU at all, so build there first, then check in Terminal
   on its desktop:
   `cp -R ~/Code/ShaderVST/build/AU/ShaderVST.component ~/Library/Audio/Plug-Ins/Components/ &&
   auval -a | grep -v appl`
5. **Picture fixes** for HiFi, Kinetic and NeonAlley (see Open problems).
6. **README**: rewrite for what now exists, with pictures of the scenes.
7. **For eacpmodels**, if wanted: a public `Renderer` setting that captures the reflection probe in steps
   (`ProbeCapture::inSteps` exists inside), which would split `neon-alley`'s 40 ms loading step.

## Decide before the first release

These are stored by hosts, so changing them later breaks users' sessions:

- Name: "VST" is a trademark of Steinberg.
- Bundle id `com.eyalamir.shadervst`, manufacturer code `EyAm`, plugin code `ShVz`.
- The order in `Scenes/SceneList.inc`: hosts automate the scene by its place in the list. Scenes added
  after a release also need a higher AU `versionHint`; `SceneInfo` has no field for that yet.

## Open problems

- **GitHub's Mac can freeze** in the movie tests. It happened once in four runs, on 2026-12-30: when
  `TransparentMovie` started, all four running suites stopped for 21 minutes, past ctest's 10-minute limit,
  until the run was cancelled. The cause is unknown, and it was never seen on `studio`. Cancel the run and
  start it again.
- **`PerformancePicture/isTheSameEveryTimeWithAModel` sometimes fails on Windows**: 2 of 12 runs of the
  suite at `ac667a9`, and 1 of 15 since. Two drawings of one recording differ, at worst by 30 of 255 over
  51 pixels, starting at one frame and fading over the next 17. That suggests one odd frame carried on by
  the model renderer's temporal history; the cause was not found. The test alone passed 64 of 64 times.
- On a very busy Mac a movie can fail with a message that the disk may be full when it is not.
- If the interface freezes for over about 1.4 s (0.34 s at 192 kHz) as Record is pressed, the sound from
  just before the click is lost.
- `Render/everySceneShowsSound` failed once for Kinetic on studio, before the readiness signal was added.
  The cause was never found, and it has not come back.
- Closing the editor still waits for a running model import.
- Windows: the real-time allocation tests don't run there (`EACP_HAS_ALLOCATION_CHECKS` is off). A clean
  build spends 6-7 minutes on eacpmodels' shaders; `-DEACP_PRECOMPILE_SHADER_BACKENDS=dxil` may help and
  is untried.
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

## GPU time, for comparison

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
