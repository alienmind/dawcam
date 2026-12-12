# Facts

Measurements behind the design. Machine: Windows 11, Visual Studio 2026, JUCE 8.0.4, SDK 10.0.26100.0.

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
only. DAWCam uses Media Foundation directly instead (capture engine + sink writer, H.264 MP4).

## Capture

Measured with `DawCamTests` on a built-in MIPI camera (Intel Lunar Lake) and a USB webcam.

- Both opened at 1920x1080, nominal 30 fps, NV12 output. Indoors they delivered 20.0 fps
  (built-in) and 24.0 fps (USB) after a 2.5 s warm-up. The first second after opening gave 3 to
  9 frames.
- A 4 s take: 78 frames written at about 20 fps, 15.6 Mbit/s. Reading the MP4 back with a
  Media Foundation source reader returned 117 frames with timestamps 0.000 to 3.867 s, so the
  encoder or decoder pads to the nominal 30 fps. Timestamps were correct.
- `MFSampleExtension_DeviceTimestamp` is present after MJPG/NV12 processing on the built-in
  camera and lies 145 to 270 ms before the frame reaches the reader.
- Measured video minus audio start: +541 and +546 ms for the first take after opening (encoder
  start), then between -65 and +102 ms.
- WAVs: 32-bit float, read back bit-exact against the ramp test signal, no dropped or repeated
  samples, including a stop and start 30 ms apart.
- Once, a take ended early with `Camera stopped (0x80070428)` (Win32 error 1064,
  ERROR_EXCEPTION_IN_SERVICE, probably the Windows camera Frame Server). The file up to that
  point was kept and the error was in the status and the take's `.log`.

## No IMFSourceReader for the camera

The first version read the camera with an `IMFSourceReader` and system memory frames. On the
built-in Intel Lunar Lake camera, Windows stopped with kernel memory corruption while it was in
use. A program cannot write kernel memory itself, so the cause is likely in a driver, and it was
not proven. The Windows Camera app, Chrome and Teams use the capture engine with GPU frames.
DAWCam does the same since 0.5.0, and that camera has recorded without a crash in that way.

## Synthetic mux test

`DawCamTests --no-video` muxes a software-encoded 320x240 30 fps H.264 clip (one white frame
at 1.000 s) with 48 kHz and 44.1 kHz WAVs (one click at the matching time) at offsets +0.5,
0 and -0.5 s. Decoded back with Media Foundation: flash at 1.000 s, click at 1.000 s, skew
0.1 ms in all six cases. Audio ends 6 to 20 ms after the WAV's length minus the offset (AAC
frame padding). This checks the mux only, not drift between the audio interface's clock and
the PC clock over a long take.
