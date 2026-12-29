# Contributing

Bug reports and ideas are welcome as [issues](https://github.com/alienmind/dawcam/issues). For a bug, say your system, your DAW
and its version, the version of DAWCam, the plugin format and the camera. The `.log` next to a take (Settings > `Keep the lossless
audio`) and `%APPDATA%\DawCam\session.log` help a lot. Look through them first: they contain folder and file names.

For a larger change, open an issue first, so we can agree on it before you spend time on it.

Reports from hosts, cameras and Macs are a help too: DAWCam was tried in few hosts and never on a Mac. Say what you saw, and where.

## Build and test

[Building](README.md#building) in the README has the commands. The tests run the capture code without a host:

```
cmake --build build --config Release --target DawCamTests
build/DawCamTests_artefacts/Release/DawCamTests.exe --no-video
```

Without `--no-video` they also open the webcam, so close other programs that use it. `DawCamSnapshot` draws the windows to PNG
files without a host or a camera.

How everything works is in [doc/ARCHITECTURE.md](doc/ARCHITECTURE.md), the look in [doc/DESIGN.md](doc/DESIGN.md), and what was
measured in [doc/FACTS.md](doc/FACTS.md).

## Rules for code

1. **Never block the host's audio thread.** Nothing reached from `processBlock` may lock, allocate, signal an event, do file or
   device I/O, or wait. When the FIFO is full the block is dropped and becomes silence in the file.
2. **Never change the main signal.** `processBlock` does not write to the buffer, and the plugin reports zero latency.
3. **One thread per side of each FIFO.** The audio thread pushes, the writer thread pops.
4. **Media Foundation camera calls stay on the camera thread.** Other threads post requests.
5. **The camera is only open while the plugin window is**, or during a background AutoRec take, which is off by default. No
   constructor, `setStateInformation` or `prepareToPlay` opens it.
6. **The camera uses `IMFCaptureEngine` with GPU frames**, not an `IMFSourceReader`. See [doc/FACTS.md](doc/FACTS.md) for why. A
   change to how the camera is opened needs a test with a real camera.
7. **Decoding and rendering video stay in DAWCam Editor**, its own process, never in the plugin.
8. **Fail visibly.** An error the user needs goes to the status line or the take's `.log`.
9. **Plugin codes, parameter ids and the `AppId` of the installer stay as they are**: saved projects and installations find the
   plugin by them.
10. Colours, fonts and shapes come from `Source/Theme.h`. A change comes with a test where one is possible. Comments say what the
    code cannot.

## Pull requests

Work in a branch. GitHub builds and tests a pull request on Windows and macOS. Say what you tested, and in which DAW. A clean
build says nothing about how a host behaves.

## License

DAWCam's code is under the [MIT license](LICENSE), and so is what you contribute.
