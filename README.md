# DAWCam

![DAWCam](doc/logo.jpg)

Audio plugin that records your webcam together with the audio passing through it. Put it at
the end of the master bus. The audio goes through unchanged, with zero added latency, and each
take is saved as one MP4:

```
<set>_YYYYMMDD_HHMMSS.mp4   video (H.264, up to 3840x2160) with the audio (AAC or lossless ALAC)
```

`<set>` is the name of the set or project the DAW has open, read from its window title (in
Live, for example, `Piano_20261212_214500.mp4`). When there is none it is `dawcam`.

VST3 on Windows. AAX is experimental. Tested in Ableton Live 12 with a USB webcam and a
built-in laptop camera. macOS builds (VST3, AU, Standalone) exist but record audio only, no
video yet, and have not been tested on a Mac.

DAWCam is the successor of [m4l-livecam](https://github.com/alienmind/m4l-livecam), which
records video only.

## Download

Get the latest build from the [Releases](https://github.com/alienmind/dawcam/releases) page
and unzip `DawCam.vst3` into `C:\Program Files\Common Files\VST3`.
A setup `.exe` that does this, and can install the Standalone, is new and untested: see
[installer/README.md](installer/README.md).

macOS (universal, Apple Silicon and Intel): copy `DawCam.vst3` into
`~/Library/Audio/Plug-Ins/VST3` and `DawCam.component` into
`~/Library/Audio/Plug-Ins/Components`. The bundles are not signed with a Developer ID or
notarized, so macOS blocks them until you run
`xattr -dr com.apple.quarantine <bundle>` on each one. On macOS DAWCam records the audio to
WAV only: there is no video capture there yet.

The AAX zip is experimental: it has never run in Pro Tools and is not PACE-signed, so only
Pro Tools Developer can load it.

## Using it

- **Camera**: click the camera name at the top right to pick a camera. The arrow next to it
  switches to the next one.
- **Folder**: the folder button at the bottom left. In Ableton Live takes go to
  `<folder of the open set>\DawCam`, elsewhere to `Videos\DawCam`.
- **Rec**: manual start and stop.
- **AutoRec**: recording follows the host. `Play` (default) records whenever the host plays.
  `Record` records while the host plays and records. A take goes on for 3 s after the host
  stops, so stopping and starting again quickly stays one take.
- **Settings** (gear icon):
  - `Save the MP4 (video + audio)`: on by default. Off records audio only.
  - `Keep the lossless audio (WAV + log)`: off by default. Also keeps a 32-bit float WAV and
    a `.log` with formats, lengths and the measured A/V offset.
  - `Video quality`: Standard, High (default) or Max.
  - `MP4 audio`: AAC 192 kbit/s (default, plays everywhere) or lossless ALAC 24-bit.
  - `Open each take in DawCam Editor`: off by default.
- **Edit**: the frame icon next to the folder opens the last take in DAWCam Editor.
- **About**: the `?` icon.

Camera, folder and settings are saved with the project. Rec, AutoRec and the follow mode can
be automated.

While a take is recorded the frame around the picture turns red and says REC. The line under the
picture says what happens now: Ready, Recording, Saved, or the error. Takes shorter than 1 second
are deleted.

## DAWCam Editor

A small app that comes with the plugin (Windows), for finishing a jam without an editing
program. It opens from the plugin's edit button, from the Start menu, or by dropping an MP4 on
it, and never changes the take: it writes `<take>_edit.mp4` next to it.

- **Title** at the start and/or the end. It starts as the set name from the file name; type
  over it and drag it where you want it on the picture.
- **Picture**: a PNG (transparency kept) or JPG, placed and sized the same way. It shows with
  the title.
- **Fades** from and to black, picture and sound together.
- **Sound**: keep the take's (its WAV when kept, else the MP4's), or use another file, such as
  the set rendered again from the DAW. `Find it` lines it up with the take by matching the
  sound; the start can also be set by hand.
- **Render** re-encodes the picture (H.264) and writes the sound as AAC or lossless ALAC.

The **Takes** tab lists the MP4s of a folder (length, size, date, whether the WAV was kept) and
does the small jobs: `Edit` opens one in the Edit tab, `Extract audio` saves its sound as a WAV
next to it, `Rename...` renames the MP4 with its WAV and .log, `Show in folder`, and
`Move to Recycle Bin` (with its WAV and .log). `Extract audio` is for a take saved without
`Keep the lossless audio`: the WAV is the MP4's AAC decoded, close to the original but not the
same file.

The preview has no sound yet.

## Known limitations

- **The plugin window must stay open to record**, unless Settings > "AutoRec with the window
  closed" is on (off by default). Then AutoRec also records with the window closed, if a take
  folder is set (chosen by hand, or a saved Live set). The camera opens when the take starts,
  so the video starts about a second after the audio, and closes 3 s after it ends.
- Video on Windows only. The macOS build records audio (WAV) only, is unsigned, and was
  only compiled in CI, never run on a Mac.
- Sync is measured, not sample accurate: in tests the video started -65 to +100 ms from the
  audio, and the MP4 is aligned with that measured offset.
- One DAWCam instance per camera.
- Capture is capped at 3840x2160. Above 1920x1080 the preview updates 10 times a second.
  In dim light many cameras drop to 20 to 24 fps.

## Building

Visual Studio 2026 with "Desktop development with C++", CMake 4.2 or later, Git.

```
cmake -B build -G "Visual Studio 18 2026" -A x64
cmake --build build --config Release --target DawCam_VST3
cmake --build build --config Release --target DawCam_AAX         # experimental
cmake --build build --config Release --target DawCam_Standalone
cmake --build build --config Release --target DawCamTests
```

The first configure clones JUCE 8.0.4. Plugins land in `build\DawCam_artefacts\Release\`.
They are not installed unless you configure with `-DDAWCAM_COPY_AFTER_BUILD=ON`.

On macOS (Xcode, CMake 3.22 or later) configure with `cmake -B build -G Xcode` and also build
`DawCam_AU`. The binaries are universal (arm64 and x86_64) for macOS 10.13 and later.

`DawCamTests.exe [folder] [--no-video]` runs the capture code without a host. Pushing a tag
`v*` builds a GitHub release.

How it works: [doc/ARCHITECTURE.md](doc/ARCHITECTURE.md). Measurements:
[doc/FACTS.md](doc/FACTS.md). To report a bug or change the code: [CONTRIBUTING.md](CONTRIBUTING.md).

## License

[MIT](LICENSE). JUCE is used under its AGPLv3 option. Distributing binaries brings in AGPLv3
obligations. The Inter font in `resources/fonts` is under the SIL Open Font License.
