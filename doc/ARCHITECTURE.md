# Architecture

## Design decisions

- **Pass-through only.** `processBlock` never writes to the buffer and reports zero latency.
  It reads the play head and copies the block into a lock-free FIFO when a take is active:
  no locks, allocation, file or device I/O on the audio thread.
- **Own FIFO, not JUCE's `ThreadedWriter`.** Its `write()` signals a `WaitableEvent`, which
  takes a mutex on the audio thread.
- **Media Foundation directly, not JUCE's `CameraDevice`.** On Windows that records WMV through
  DirectShow at a fixed 894,960 bit/s (FACTS).
- **Capture engine with GPU frames.** An `IMFSourceReader` with system memory frames crashed
  Windows on an Intel Lunar Lake built-in camera (FACTS). One stream of frames feeds both the
  preview and the encoder, so they never fight over the camera.
- **Camera only while the editor is open.** By default nothing records in the background.
  Closing the window ends the take and releases the camera. The opt-in exception is background
  AutoRec, below.
- **Record separately, mux after.** Audio goes to a WAV and video to `<base>_video.mp4` on their
  own threads. After the take a worker builds the final MP4 aligned by the measured offset.
  The WAV is the lossless master and the fallback when the mux fails.
- **Measured sync, not sample accurate.** Both sides are stamped with QPC; the audio time is
  when the host handed over the block, before the output latency.

## Files of a take

```
<set>_YYYYMMDD_HHMMSS.mp4         final: H.264 copied + AAC 192 kbit/s or ALAC 24-bit
<set>_YYYYMMDD_HHMMSS_video.mp4   camera output, deleted after a good mux
<set>_YYYYMMDD_HHMMSS.wav         audio through the plugin, 32-bit float, host rate
<set>_YYYYMMDD_HHMMSS.log         formats, lengths, video_start_minus_audio_start_ms, errors
```

`<set>` comes from `TakeFiles::currentSetName`, read once when the take starts, on the Recorder
thread. First the host's main window title: the top-level, unowned, visible window of our own
process, read with `InternalGetWindowText` (`GetWindowText` would send `WM_GETTEXT` to the
message thread and wait on it). The title must name a known host ("Piano* - Ableton Live 12
Suite" gives "Piano"); the title sees a Save As at once. Then, in Live, the `.als` name from the
log line that also gives the folder. Otherwise `dawcam`. Only Live's title format was seen; the
other hosts' formats in `setNameFromWindowTitle` are guesses.

The WAV and `.log` are kept when the user asks (Keep the lossless audio), when the MP4 is off
(audio only), or when the mux fails or is impossible: they are needed to rebuild the take.

## Source layout

```
Source/
  PluginProcessor.h/.cpp   pass-through, parameters, state
  PluginEditor.h/.cpp      preview, controls, Settings and About panels
  Theme.h/.cpp             the look of the plugin and of DawCam Editor (doc/DESIGN.md)
  AudioCapture.h/.cpp      audio thread -> FIFO -> WAV writer thread
  VideoCapture.h/.cpp      Media Foundation camera, preview, H.264 writer
  Recorder.h/.cpp          when takes start and stop, take .log, short clip removal
  Muxer.h/.cpp             final MP4: H.264 copy + AAC or ALAC
  TakeFiles.h/.cpp         file names, set name, Live set folder
  SessionLog.h/.cpp        session.log in the user's app data, flushed line by line
  Edit/                    the take editor's engine, shared by DawCam Editor and the tests
    EditModel              settings, title and fade timing, drawing the overlays
    MediaIO                Media Foundation: decode frames, encode H.264, read any audio
    AudioAlign             where a take sits in another recording (cross-correlation)
    EditRender             one edited MP4: frames drawn and re-encoded, sound cut and faded, mux
Editor/                    DawCam Editor app: window, preview, frame player thread
resources/                 logo, icon and fonts, embedded with juce_add_binary_data
tests/DawCamTests.cpp      runs the capture code without a host
tests/DawCamSnapshot.cpp   draws the windows to PNG files, with SnapshotFakes for the camera
```

## Threads

| Thread | Owner | Does |
|---|---|---|
| Host audio thread | host | `processBlock`: reads the play head, pushes the block to `AudioCapture` |
| DAWCam audio writer | `AudioCapture` | polls the FIFOs every 5 ms, writes WAV files |
| DAWCam camera | `VideoCapture` | Media Foundation: reads frames, makes the preview, writes MP4 |
| DAWCam control | `Recorder` | polls inputs every 10 ms, starts, stops and finishes takes |
| Message thread | host | editor; reads published state, posts requests |

## Audio path

The audio thread reads one atomic word, `(sequence << 32) | takeId`, written by the control
thread. When the wanted take differs from the one it is feeding, it pushes a `switchTake` event
stamped with the current position in the sample stream, the QPC time and the host sample
position. It then copies the block into the FIFO (30 s at the host rate). At the end of the block
it stores the sequence it saw (`ackSeq`).

The writer thread always reads the sample count before looking at events. An event is pushed
before the samples it precedes, so this order guarantees the event is visible. It writes samples
up to the next event's position, applies the event, and repeats. A switch closes the current
WAV (the writer is deleted, which rewrites the header) and opens the next one.

If the FIFO is full the block is dropped and counted. The next block pushes a `gap` event and the
writer inserts that many zeros, so the WAV keeps its length and its alignment with the video.

A take can end without a switch event in two cases, both handled by `forceClose` on the writer
thread after it drains:

- it never started: the control thread asks once `ackSeq` shows the audio thread ran a whole
  block after the stop request;
- the host stopped calling `processBlock`: the control thread asks after 2 s without an ack.

## Video path

The camera thread does not exist until the editor opens. `DawCamAudioProcessorEditor`'s
constructor calls `processor.editorOpened()`, which calls `VideoCapture::open(selectedCamera)`
(starting the thread) and `Recorder::setEditorOpen(true)`. The destructor calls
`editorClosed()`: the Recorder stops wanting a take, `VideoCapture::close()` finalizes the
active MP4 (the file is kept), fails queued takes with "camera closed", releases the camera,
shuts down Media Foundation and joins the thread, and Rec is reset. A restored state only
remembers the camera name. `startRecording` while closed fails the take at once.

Background AutoRec (Settings > "AutoRec with the window closed", state `recordInBackground`,
off by default). The processor runs a 50 ms `juce::Timer` on the message thread. With the
editor closed, when `Recorder::autoRecWantsTake()` turns true it checks
`Recorder::hasChosenFolder()` once (a folder chosen by hand, or the folder of a saved Live set
read from Live's log; not the built-in default). If there is one it calls
`VideoCapture::open()` and then `Recorder::setBackgroundActive(true)`, so the take is queued
on a camera that accepts it; the video starts once the camera delivers, about a second later,
and the mux aligns it with the measured offset. If not, the status line says so and nothing
records. 3 s after the take ends with no new one, the timer calls `VideoCapture::close()`.
Closing the editor during an AutoRec take keeps the camera and the take when the setting allows
it. Opening the editor during a background take keeps the camera open instead of reopening it.
Rec never records with the editor closed.

The camera thread enumerates devices with `MFEnumDeviceSources`. Every camera is listed.

It activates the chosen camera and hands it to an `IMFCaptureEngine` with a D3D11 device
manager (`MF_CAPTURE_ENGINE_D3D_MANAGER`), so frames stay on the GPU as in the Camera app,
Chrome and Teams. If no D3D11 device can be made, the engine runs with system memory frames.
On the stream the driver marks for preview it picks the type with the largest size up to
3840x2160, preferring 24 fps or more, then NV12, YUY2, MJPG, and asks the preview sink for
NV12 at that size and rate.

The engine calls `OnSample` and `OnEvent` on Media Foundation's threads. They only push into
`EngineMailbox` (at most 3 frames; more are counted as dropped) and notify the camera thread,
which makes every Media Foundation call itself. Every wait for an engine event is bounded
(10 s to start, 3 s to stop), so `close()` never reaches `stopThread`'s forced kill. An
engine error event ends the take and closes the camera with "Camera stopped (0x...)".

Each frame:

- If the editor is open, it is turned into a preview of at most 640 pixels wide (BT.601).
  `IMF2DBuffer2::Lock2DSize` gives the real pitch and copies a GPU texture to memory. Above
  1920x1080 only one frame every 100 ms is read back: a 4K NV12 frame is about 12 MB.
- If a take is active, its timestamp is rebased to zero and it goes to an `IMFSinkWriter`
  (H.264 High profile, bitrate from the quality setting, 2 to 100 Mbit/s). The writer tries
  hardware encoders first, given the same D3D11 device so they read the textures directly, and
  falls back to software.

The first frame's time is `MFSampleExtension_DeviceTimestamp` (QPC in 100 ns units) when it lies
0 to 1 s before arrival, otherwise the arrival time. The take's `.log` says which.

Start and stop requests are handled in order, so after a quick stop and start the camera
finalizes the first MP4 before it opens the second. The second take loses the frames during
that finalize, and its measured offset includes it.

## Takes

`Recorder` wants a take when Rec is on, or AutoRec is on and the transport matches the follow
mode. On a change it starts or stops. A stopped take goes on the `finishing` list and finishes
on its own while a new take may already be running.

AutoRec takes are debounced. When the transport stops, the take records on for
`autoRecStopHoldSeconds` (3 s); play again within it and the take goes on, so stop and play
bursts make one file, not one per press. The file ends with those 3 s of whatever the bus played
(silence or a tail). Only a transport stop is held: AutoRec turned off, or the window closing
without background recording, ends the take at once. Rec takes are never held.

Once audio and video are both closed:

- shorter than 1 s (longest of audio and video): all its files are deleted. For an AutoRec take
  the length is how long the transport ran, without the hold;
- otherwise an empty WAV is deleted and the `.log` is written. When the mux succeeds and
  the take does not keep its WAV, the mux job deletes the WAV and the `.log`. A failed or
  impossible mux always keeps them.

Settings are copied into the `Take` when it starts (`wantsVideo`, `keepWav`, `codec`), so a
change mid-take applies to the next one. State properties: `saveMp4` (default true; false
records no video and always keeps the WAV), `keepLosslessAudio` (default false), `mp4Audio`
(0 AAC 192 kbit/s, 1 ALAC 24-bit), `videoQuality` (0 standard, 1 high, 2 max: 0.10, 0.25 and
0.50 bits per pixel per frame, read by `VideoCapture` when a take starts).

A sample rate or channel change bumps `AudioCapture::formatEpoch`. The active take ends and a
new one starts if still wanted.

File names come from the start time to the second. If any of `.wav`, `.mp4`, `.log` (or a `.txt` from older versions) exists, or
the name equals the previous take's, `_2`, `_3`... is appended.

## Session log

`SessionLog` appends one line per event to `%APPDATA%\DawCam\session.log` (the JUCE
`userApplicationDataDirectory`): instances created and destroyed, `prepareToPlay`, the editor,
background AutoRec, the camera opening, closing and its errors, the encoder chosen, each take's
start, stop, close or drop, and each mux. Each line is flushed with `FlushFileBuffers`, so the
lines before a crash or a blue screen are on disk. Every process writes to the same file; each
line carries an 8-digit session id. A new session notes ids from the file's last 256 KB with a
`session start` but no `session end`. Over 1 MB the file moves to `session.old.log` when a
session starts. It locks and writes to disk, so it is never called from the audio thread, and
only for events, never per block or per frame. The test app writes to it too (its lines say
`DawCamTests.exe`), and never writes a `session end`.

## Mux

The `DawCam mux` ThreadPool job (`Muxer.cpp`) runs after both sides of a take are closed. It
copies the H.264 samples as they are and encodes the WAV to AAC 192 kbit/s (44.1 or 48 kHz
only) or ALAC 24-bit (any rate), shifted by `video_start_minus_audio_start_ms`. On success it
deletes `_video.mp4`. On failure it keeps every input and writes the reason to the `.log`.

## Alignment

Video and audio start from the same trigger but not at the same instant: the camera needs up
to a frame, and the first take after loading also waits for the H.264 encoder to start (about
0.5 s). Measured offsets in tests were -65 to +100 ms after the first take.

## Output folder

In Ableton Live the default folder is `<folder of the open set>/DawCam`. Live gives plugins
no set path, so `TakeFiles::liveSetFolder` reads the last `Loading document` line of Live's
Log.txt. Choosing a folder by hand turns this off. Other hosts use `Videos/DawCam`.

## DawCam Editor

A separate executable (`DawCamEditor` target, "DawCam Editor.exe"), so decoding and a full
re-encode never run in the DAW's process. The build copies it into each plugin bundle's
`Contents/Resources` and next to the Standalone; the plugin finds it there from its own module
path and starts it with the take as the only argument. It runs one instance: a second start
hands the file to the open window.

- **Preview**: `FramePlayer` owns a `MediaIO::VideoReader` on its own thread (Media Foundation
  per thread) and publishes copies of frames. The preview draws with `Edit::drawOverlays`, the
  same function the render uses.
- **Render** (`EditRender::render`, worker thread): every frame decoded to RGB32, overlays and
  the fade drawn with JUCE `Graphics`, converted to NV12 (BT.709, limited range) and encoded
  with the sink writer at about 0.12 bit per pixel and frame. Frame times are kept, so a
  camera's uneven timing stays as it was. The sound is cut to the first frame, faded and written
  to a WAV, then `Muxer::mux` with offset 0 builds the MP4. Temporary files are deleted on
  success and failure.
- **Take sound**: `<base>.wav` from `video_start_minus_audio_start_ms` in the `.log` when both
  are kept (exact), else the MP4's own track.
- **Another sound**: `AudioAlign::find` reduces both to mono at 4 kHz and cross-correlates up to
  60 s of the take against up to 30 min of the other file with one FFT, normalised by the
  other's energy under the take at each lag. Good to 0.25 ms. The result is where in the other
  file the first video frame is.
- **Takes tab** (`TakesComponent`, file work in `TakeLibrary`): lists `*.mp4` of a folder
  except the camera's `<base>_video.mp4`, newest first; the folder is kept in
  `%APPDATA%\DawCam\DawCam Editor.settings`, default `Videos\DawCam`, and follows a take
  opened from the plugin. Lengths come from a `MediaIO::VideoReader` per file on a worker thread.
  Rename and the Recycle Bin move `<base>.mp4`, `.wav` and `.log` together; a rename that fails
  half way moves the done ones back. `MediaIO::extractAudio` decodes the first audio track with
  a source reader and streams it to a 32-bit float WAV through a `juce::TemporaryFile`, so a
  stopped or failed run leaves nothing. It writes `<base>.wav`, or `<base>_audio.wav` when a
  kept WAV has that name.

## Tests

`DawCamTests [folder] [--no-video]` records takes with a fake audio thread and, without
`--no-video`, the real camera, then reads the files back. It always runs the synthetic mux
tests: a generated H.264 clip and WAV muxed with AAC and ALAC at 44.1, 48 and 96 kHz, checked
for A/V sync within 0.1 ms and, for ALAC, bit-exact audio. Also:
the take editor's engine: title timing, `.log` offset, alignment on synthetic noise (found to
the sample), a write and read round trip (orientation, colour), and two renders of a synthetic
take (fade from black, title placed, sound lined up within 0.3 ms with ALAC and 5 ms with AAC
after a swap at another sample rate).
`DawCamTests --list-cameras` (opens none) and
`DawCamTests --mux <video.mp4> <take.wav> <offset_s> <out.mp4> [alac]`.

## Release

`.github/workflows/release.yml` runs on a pushed tag `v*`, and on pushes to `main`, pull requests
or by hand (then it only uploads the zips as workflow artifacts). The `windows` job builds the VST3, the experimental AAX
(unsigned) and the tests on `windows-latest`. The `macos` job builds universal (arm64 and
x86_64) VST3, AU, Standalone, experimental AAX and the tests on `macos-latest` with the Xcode
generator, ad-hoc signs the bundles and zips them with `ditto` so bundles survive. Both run
the tests with `--no-video` (a failure does not block the release). On a tag, the `release`
job waits for both, downloads all zips and creates one GitHub release.

On macOS `VideoCapture` and `Muxer` are stubs: the editor shows "no video on this platform",
every video take closes at once with that error, and the take keeps only its WAV.
