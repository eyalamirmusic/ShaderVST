# Recordings and movies

Recording keeps what was played and every control as it moved, but no picture. A movie
is rendered from that later, when the user asks for one, so a slow GPU or a closed
editor costs it no frames.

## From the host to a movie

1. `VisualizerPlugin::process()` pushes every block into the `AudioTap`, which holds the
   last second or so for the pre-roll, and into the `PerformanceRecorder`.
2. `PerformanceSession` starts and stops the recorder for the editors, which it
   outlives. It also stops one that was interrupted: by another audio format or by a
   full disk.
3. `PerformanceReader` reads the file back, and `listPerformances()` fills the
   `RecordingsList`.
4. "Export..." in the `MovieControls`, on the list's rows and on the `RecordingCard`,
   opens the `ExportPage`, where the user chooses the movie's size, frame rate and, where
   the system can write one, a transparent background.
5. `MovieSession` runs one `MovieRender` at a time. For each frame, that draws the
   `PerformancePicture`, adds the `PerformanceSound` and gives both to the
   `MovieWriter`.
6. `MovieControls` saves a copy of the finished movie, lets the user drag it out, or
   opens the page again for another one.

`MovieSession::start()` takes the movie's settings, a `MovieFormat`. A new setting becomes
a member of it, goes into the mark that `MovieFolder.cpp` writes, whose last four bytes
still have room beside the transparency, and gets a row on the `ExportPage`, whose
`numSettings` makes it taller. At the smallest editor size there is no room for another.

The page starts with the settings of the recording's finished movie, or else with
`getFormat()`: those of the last export since the plugin was loaded, and at first 1920 by
1080 at 60 frames per second. It offers only what the `MovieWriter` takes: even sizes, and
frame rates that divide 600.

`ShaderVSTSnapshot --movie take.shadervst out.mp4` does step 5 without the plugin, and
with `--transparent` and an `out.mov` it makes a transparent movie.

## Transparent movies

`MovieFormat::transparentBackground` makes a QuickTime .mov with HEVC and alpha instead of
an .mp4 with H.264, which holds no alpha. Only Apple systems with that encoder can write
one: `MovieRender::canBeTransparent()` tells, and the page leaves the row out elsewhere.

- The scenes are drawn as "Without a background" in `AddingAScene.md` says. A scene that
  cannot be transparent stays opaque in the same movie. The page reads which scenes the
  recording shows, on a pool thread, and names those that stay solid. If all do, the
  box cannot be ticked.
- The view draws premultiplied colours, which eacp's encoder takes as they are. Where the
  encoder cannot capture the view, `drawNextFrame()` and `renderToImage()` give straight
  ones, which it multiplies. The movie's colours are premultiplied either way, and so is
  what `Video::toImage()` returns for it.
- The bitrate is the same as for H.264: HEVC needs less for the picture, and the alpha
  gets the rest.

The picture must depend on nothing but the file and the movie's format, to be the same
every time: a scene may not read the clock or an unseeded random number. Neon Alley's
last bit is not always repeatable, and the cause is unknown.

## Threads

- **Audio thread**: `BlockFeed::push()` copies the block into a queue. It neither
  allocates nor locks. `AudioThreadLink` takes the feed back before it is destroyed.
- **The feed's thread**, one per recording: about every 5 ms it writes what is in the
  queue, fills gaps with silence (`SoundTimeline`) and writes the controls that changed
  (`ChangeClock` places them in the sound).
- **The controls' thread**, one per recording: looks for changed controls about every
  5 ms. It never writes, so a slow disk makes no change late.
- **Message thread**: everything else, including the rendering. `MovieRender` works in
  slices of 8 ms, so that the editor goes on.
- **Pool threads**: listing the recordings, and copying a movie.

## The file

A `.shadervst` file is a signature, a version and then pieces: the start with the format
and every control, audio as 32-bit floats, changes of controls, and an end.
`PerformanceFile.h` describes each. Every piece has checksums, so a file that was cut
short by a crash can be used up to its last whole piece. A reader skips pieces it does
not know: add a new type rather than a new version.

Controls are saved by parameter id, and choices such as the scene by the text of their
own id. Those ids may never change, as for sessions.

`PerformanceReader` maps the file, so that a recording can be renamed or deleted while its
movie is made: on Windows, an open `eacp::File` prevents both. The price is that reading a
mapped file ends the process if the file was made shorter or its disk is lost. So never
make a recording shorter once it is stopped. `readPerformanceInfo()`, which the list also
calls for one that is being recorded, uses an `eacp::File`, as the recorder cuts off what
a full disk left. It opens a file only for a moment: `retryWhileInUse()` waits for that
before a rename or a delete.

## Where files live

Both folders are in the user's application data, under `Eyal Amir/ShaderVST`, and shared
by the app and every host that runs no sandbox.

- `Performances`: kept until the user deletes them. `RecordingLock` tells a file that is
  being recorded, by any process, from what a crash left.
- `Movies`: one per recording, the last that was made, found by a mark at the end of the
  .mp4 or .mov and not by its name. Deleting the last copy of a recording deletes its
  movie. One that is cancelled or fails leaves only the movie that was there before, and
  what a crash left half-made is removed after a day, when the next movie starts.

The mark holds the recording's id and the movie's settings. Asked for the same settings
again, a session gives back the finished movie. With others it makes a new one, which
replaces the old one once it is complete, under the old one's name, as a host's project
may refer to it. A transparent movie cannot take the name of a usual one, nor the other
way round, as the extension differs: the new one is moved into the folder first, and then
the old one is deleted. If a crash comes between, the later one counts, and the next movie
removes the other. A copy of the old one that is under way still gets all of it. Windows may
refuse to replace a file in use: the new movie then goes beside it, the later one counts,
and the next movie removes the other. The first marks held no settings: those movies are
1920 by 1080 at 60 frames per second.

Tests give the sessions a folder of their own with `setFolder()`.

## Platforms

Recording works everywhere, but a movie needs eacp's video encoder. Where eacp sets
`EACP_HAS_CAPTURE`, `MovieRender.cpp` is built, and elsewhere `MovieRender-Default.cpp`,
whose `isSupported()` is false. The editor then shows no Record and no Recordings
button. Both switch on by themselves once eacp has an encoder for another platform.
