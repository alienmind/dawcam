# LiveCam

![LiveCam](doc/logo.jpg)

Audio plugin (VST3 on Windows today, AAX experimental; macOS planned) that records your webcam
together with the audio passing through it. Put it at the end of the master bus. The audio goes
through unchanged, with zero added latency, and each take is saved as one file:

```
livecam_YYYYMMDD_HHMMSS.mp4   video (H.264, up to 1920x1080) with the audio (AAC or lossless ALAC)
```

Optionally, with Settings > "Keep the lossless audio (WAV + log)":

```
livecam_YYYYMMDD_HHMMSS.wav   the audio through the plugin, lossless 32-bit float, host rate
livecam_YYYYMMDD_HHMMSS.log   formats, lengths, the measured A/V start offset, any errors
```

The WAV and the `.log` are also kept, whatever the setting, when the MP4 is turned off (audio
only) or its audio could not be added: they are then needed to rebuild the take.

This is the native rewrite of the LiveCam Max for Live device.
The device runs in an embedded browser that cannot receive Live's audio, so it records video
only. This one records both. Windows only for now. Tested in Ableton Live 12 with a USB webcam
and a built-in laptop camera.

## Download

Windows builds are on the [Releases](https://github.com/alienmind/livecam/releases) page. Unzip `LiveCam.vst3` into `C:\Program Files\Common Files\VST3`. The AAX zip is experimental: never tested in Pro Tools and not PACE-signed. Tagging `v*` builds and publishes a release (`.github/workflows/release.yml`).

## Using it

- **Camera**: the camera name at the top right opens a list of cameras. The arrow button next
  to it switches to the next one. The choice is saved with the project.
- **Folder**: the folder button at the bottom left. In Ableton Live the default is
  `<folder of the open set>\LiveCam`, otherwise `Videos\LiveCam`. Saved with the project.
- **Rec**: manual start and stop.
- **AutoRec**: when on, recording follows the host transport. The menu next to it picks what it
  follows:
  - `Play` (default): records whenever the host plays.
  - `Record`: records while the host is playing *and* reports recording (Live's Arrangement
    Record).
- Rec, AutoRec and the follow mode are plugin parameters, so they can be automated. Rec is
  always off when a project loads, so a project saved mid-take does not start recording.
- A red ring shows while recording. The status pill says Ready, REC, Saved <name>, or the error.
- Double-click the LiveCam title for the About panel.
- **Settings** (gear icon at the top right), saved with the project:
  - `Save the MP4 (video + audio)`: on by default. Off records audio only, to a WAV.
  - `Keep the lossless audio (WAV + log)`: off by default.
  - `Video quality`: Standard (about 6 Mbit/s at 1080p30), High (about 15, default), Max
    (about 31).
  - `MP4 audio`: AAC 192 kbit/s (default, plays everywhere, 44.1 or 48 kHz only) or lossless
    ALAC 24-bit (any sample rate; fewer players and editors accept it).

Takes shorter than 1 second are deleted (transport blips). A stop followed straight away by a
start keeps both takes, under different names.

### Aligning video and audio

The two files start from the same trigger but not at the same instant: the camera needs up to a
frame, and the first take after loading also waits for the encoder to start. The `.log` file
gives `video_start_minus_audio_start_ms` and says which way to move the video. In tests this
was between -65 and +100 ms.

## How it works

- `processBlock` never writes to the buffer. It reads the host's play head, then copies the
  block into a lock-free FIFO when a take is active. No locks, allocation, file or device I/O.
- A writer thread drains the FIFO into the WAV.
- A camera thread owns the webcam through Windows Media Foundation's capture engine, with
  frames on the GPU. The same frames feed the preview and the H.264 encoder, so preview and
  recording never fight over the camera.
- A control thread turns Rec, AutoRec and the transport into takes and finishes each take.
- After each take a worker thread builds the final `livecam_*.mp4`: the camera's H.264 copied
  as is plus the WAV as AAC or ALAC, aligned with the measured offset. If muxing fails, `livecam_*_video.mp4` is kept and the `.log` says why.
- In Ableton Live, takes go to `<folder of the open set>/LiveCam` by default (read from Live's
  Log.txt; Live gives plugins no set path). The folder button switches to a fixed folder.
- **Nothing records in the background.** The camera opens when the plugin window opens and is
  released when it closes; closing the window ends the take. Keep the window open to record.

See [doc/ARCHITECTURE.md](doc/ARCHITECTURE.md) and [doc/FACTS.md](doc/FACTS.md).

```
livecam/
  CMakeLists.txt
  Source/
    PluginProcessor.h/.cpp   pass-through, parameters, state
    PluginEditor.h/.cpp      preview and controls
    AudioCapture.h/.cpp      audio thread -> FIFO -> WAV writer thread
    VideoCapture.h/.cpp      Media Foundation camera, preview, MP4 writer
    Recorder.h/.cpp          when takes start and stop, take .log, short clip removal
    TakeFiles.h/.cpp         file names
  tests/LiveCamTests.cpp     runs the capture code without a host
```

## Known limitations

- Windows only. On other platforms it builds but records no video.
- **AAX is experimental**: it builds, but it has never run in Pro Tools. The build is not
  PACE-signed, so release Pro Tools will not load it; only Pro Tools Developer can.
- Sync is measured, not sample accurate. The audio time is when the host handed the block to
  the plugin, which is before you hear it by the output latency.
- The plugin window must stay open to record. Closing it ends the take and releases the camera.
- Only one LiveCam instance can use a camera at a time.
- Capture is capped at 1920x1080. A camera running at a lower frame rate in dim light (both
  cameras tested ran at 20 to 24 fps indoors) records at that rate.

## Building

Toolchain as for SoundFork: Visual Studio 2026 with "Desktop development with C++", CMake 4.2
or later, Git.

```
cmake -B build -G "Visual Studio 18 2026" -A x64
cmake --build build --config Release --target LiveCam_Standalone
cmake --build build --config Release --target LiveCam_VST3
cmake --build build --config Release --target LiveCam_AAX         # experimental
cmake --build build --config Release --target LiveCamTests
```

The first configure clones JUCE 8.0.4 and takes a few minutes.

Outputs:

- `build\LiveCam_artefacts\Release\VST3\LiveCam.vst3`
- `build\LiveCam_artefacts\Release\AAX\LiveCam.aaxplugin` (experimental, unsigned)
- `build\LiveCam_artefacts\Release\Standalone\LiveCam.exe`
- `build\LiveCamTests_artefacts\Release\LiveCamTests.exe`

The VST3 is not installed by default. To copy it into `C:\Program Files\Common Files\VST3`
after each build, configure with `-DLIVECAM_COPY_AFTER_BUILD=ON`. Close Live first: Live locks
a loaded plugin and the copy fails with `file INSTALL cannot copy file`.

`LiveCamTests.exe [folder] [--no-video]` records a few takes with a fake audio thread and, unless
`--no-video` is given, the real camera, then reads the files back and checks them. It always
runs the synthetic mux tests: a generated H.264 clip and WAV muxed with AAC and ALAC at 44.1,
48 and 96 kHz, checked for A/V sync (within 0.1 ms) and, for ALAC, bit-exact audio. Also:
`LiveCamTests --list-cameras` (opens none) and
`LiveCamTests --mux <video.mp4> <take.wav> <offset_s> <out.mp4> [alac]`.

## License

[MIT](LICENSE). JUCE is used under its AGPLv3 option. Distributing binaries brings in AGPLv3
obligations, so check this before publishing a release.
