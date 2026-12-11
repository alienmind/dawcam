# Facts

## JUCE 8.0.4 CameraDevice on Windows

Read from `modules/juce_video/native/juce_CameraDevice_windows.h`:

- Needs `JUCE_USE_CAMERA=1` (default 0). Built on DirectShow: capture filter -> Smart Tee ->
  Sample Grabber (RGB24) for preview, and the capture pin -> `WMAsfWriter` for recording.
- `getFileExtension()` returns `.wmv`. The ASF profile is hard-coded: WMV3 (Windows Media
  Video 9) video only, `bitrate="894960"`, about 0.9 Mbit/s whatever the resolution.
- `startRecordingToFile(file, quality)`: quality 0, 1, 2 only picks the frame rate (10, 15,
  30 fps). Starting and stopping a recording stops and restarts the whole graph, so the preview
  pauses.
- `VideoCapture::open` defaults to at most 1024x768.
- `getTimeOfFirstRecordedFrame()` is wall clock at the first frame minus a fixed 0.1 s minus
  the pin's reported latency.
- No audio path.

Conclusion: it records, but at a quality well below what a webcam delivers, in WMV, video
only. LiveCam uses Media Foundation directly instead (source reader + sink writer, H.264 MP4).

## Measured with LiveCamTests (2026-12-11)

Machine: Windows 11 10.0.26300, Visual Studio 2026, JUCE 8.0.4, SDK 10.0.26100.0.
Cameras: "Camera Sensor Front" (Intel LNL, MIPI) and "Logitech Webcam C925e".

- Both cameras opened at 1920x1080, nominal 30 fps, NV12 output. Indoors they delivered
  20.0 fps (Intel) and 24.0 fps (Logitech), measured on the preview after a 2.5 s warm-up.
  The first second after opening gave 3 to 9 frames.
- A 4 s take: 78 frames written at about 20 fps, 15.6 Mbit/s. Reading the MP4 back with a
  Media Foundation source reader returned 117 frames with timestamps 0.000 to 3.867 s, so the
  encoder or decoder pads to the nominal 30 fps. Timestamps were correct.
- `MFSampleExtension_DeviceTimestamp` is present after MJPG/NV12 processing on the Intel camera
  and lies 145 to 270 ms before the frame reaches the reader.
- Measured video minus audio start: +541 and +546 ms for the first take after opening (encoder
  start), then between -65 and +102 ms.
- WAVs: 32-bit float, read back bit-exact against the ramp test signal, no dropped or repeated
  samples, including a stop and start 30 ms apart (two files, both complete).
- Once, one take ended early with `Camera stopped (0x80070428)` (Win32 error 1064,
  ERROR_EXCEPTION_IN_SERVICE, probably the Windows camera Frame Server). It did not happen
  again in the next run. The file up to that point was kept and the error was in the status
  and the sidecar.

## Build environment

- During this work the fetched JUCE checkout (`build/_deps/juce-src`) had two files corrupted
  between two builds, with unchanged timestamps (`juce_Thread.h`, `juce_Component.cpp`), and a
  delete there returned "Input/output error" once. A fresh `git checkout` of `modules`
  fixed it, and all 4217 files then matched git. Cause unknown: a scanner or a disk problem.
