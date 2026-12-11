# LiveCam

Audio plugin (VST3 on Windows today; macOS planned) that records your webcam together with
the audio passing through it. Put it at
the end of the master bus. The audio goes through unchanged, with zero added latency, and each
take is saved as:

```
livecam_YYYYMMDD_HHMMSS.mp4   video, H.264, up to 1920x1080, about 15 Mbit/s at 1080p30
livecam_YYYYMMDD_HHMMSS.wav   the audio through the plugin, 32-bit float, host sample rate
livecam_YYYYMMDD_HHMMSS.txt   formats, lengths and the measured start offset between the two
```

This is the native rewrite of the LiveCam Max for Live device (version 2.0.0, like the device).
The device runs in an embedded browser that cannot receive Live's audio, so it records video
only. This one records both. Windows only for now. It has not been tested in a DAW yet.

## Using it

- **Camera**: the camera name at the top right opens a list of cameras. The arrow button next
  to it switches to the next one. The choice is saved with the project.
- **Folder**: the folder button at the bottom left. Default is `Videos\LiveCam`. Saved with the
  project.
- **Rec**: manual start and stop.
- **AutoRec**: when on, recording follows the host transport. The menu next to it picks what it
  follows:
  - `Record` (default): records while the host is playing *and* reports recording
    (Live's Arrangement Record).
  - `Play`: records whenever the host plays. For hosts that never report recording.
- Rec, AutoRec and the follow mode are plugin parameters, so they can be automated. Rec is
  always off when a project loads, so a project saved mid-take does not start recording.
- A red ring shows while recording. The status pill says Ready, REC, Saved <name>, or the error.
- Double-click the LiveCam title for the About panel.

Takes shorter than 1 second are deleted (transport blips). A stop followed straight away by a
start keeps both takes, under different names.

### Aligning video and audio

The two files start from the same trigger but not at the same instant: the camera needs up to a
frame, and the first take after loading also waits for the encoder to start. The `.txt` file
gives `video_start_minus_audio_start_ms` and says which way to move the video. In tests this
was between -65 and +100 ms.

## How it works

- `processBlock` never writes to the buffer. It reads the host's play head, then copies the
  block into a lock-free FIFO when a take is active. No locks, allocation, file or device I/O.
- A writer thread drains the FIFO into the WAV.
- A camera thread owns the webcam through Windows Media Foundation. The same frames feed the
  preview and the H.264 encoder, so preview and recording never fight over the camera.
- A control thread turns Rec, AutoRec and the transport into takes and finishes each take.
- After each take a worker thread builds the final `livecam_*.mp4`: the camera's H.264 copied
  as is plus the WAV as AAC 192 kbit/s, aligned with the measured offset. The WAV is kept for
  the final cut. If muxing fails, `livecam_*_video.mp4` is kept and the sidecar says why.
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
    Recorder.h/.cpp          when takes start and stop, sidecar, short clip removal
    TakeFiles.h/.cpp         file names
  tests/LiveCamTests.cpp     runs the capture code without a host
```

## Known limitations

- Windows only. On other platforms it builds but records no video.
- Video and audio are two files, not one muxed MP4.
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
cmake --build build --config Release --target LiveCamTests
```

The first configure clones JUCE 8.0.4 and takes a few minutes.

Outputs:

- `build\LiveCam_artefacts\Release\VST3\LiveCam.vst3`
- `build\LiveCam_artefacts\Release\Standalone\LiveCam.exe`
- `build\LiveCamTests_artefacts\Release\LiveCamTests.exe`

The VST3 is not installed by default. To copy it into `C:\Program Files\Common Files\VST3`
after each build, configure with `-DLIVECAM_COPY_AFTER_BUILD=ON`. Close Live first: Live locks
a loaded plugin and the copy fails with `file INSTALL cannot copy file`.

`LiveCamTests.exe [folder] [--no-video]` records a few takes with a fake audio thread and, unless
`--no-video` is given, the real camera, then reads the files back and checks them.

## License

[MIT](LICENSE). JUCE is used under its AGPLv3 option. Distributing binaries brings in AGPLv3
obligations, so check this before publishing a release.
