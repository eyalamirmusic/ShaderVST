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
4. `MovieSession` runs one `MovieRender` at a time. For each frame, that draws the
   `PerformancePicture`, adds the `PerformanceSound` and gives both to the
   `MovieWriter`.
5. `MovieControls` saves a copy of the finished movie, or lets the user drag it out.

`ShaderVSTSnapshot --movie take.shadervst out.mp4` does step 4 without the plugin.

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
- `Movies`: one per recording, found by a mark at the end of the .mp4 and not by its
  name. Deleting the last copy of a recording deletes its movie. One that is cancelled or
  fails leaves nothing, and what a crash left half-made is removed after a day, when the
  next movie starts.

Tests give the sessions a folder of their own with `setFolder()`.

## Platforms

Recording works everywhere, but a movie needs eacp's video encoder. Where eacp sets
`EACP_HAS_CAPTURE`, `MovieRender.cpp` is built, and elsewhere `MovieRender-Default.cpp`,
whose `isSupported()` is false. The editor then shows no Record and no Recordings
button. Both switch on by themselves once eacp has an encoder for another platform.
