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
only. LiveCam uses Media Foundation directly instead (capture engine + sink writer, H.264 MP4).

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
  and the take's report.

## Windows crashes with the built-in Intel camera (2026-12-11 and 12)

Machine as above: Lenovo, Intel Lunar Lake, camera "Camera Sensor Front" = OV32C4 sensor on
the Intel IPU (`iacamera64.sys`, `iaisp64.sys`, `ov32c4.sys`, `iactrllogic64.sys`, all dated
2025-02-11), user-mode part `intelic.dll` 63.22000.3.18255 in the Frame Server.

LiveCam then read it with an `IMFSourceReader` (`MF_SOURCE_READER_ENABLE_ADVANCED_VIDEO_PROCESSING`,
first video stream, 1920x1080 NV12, system memory frames).

- 12-12 07:15:06 Live created LiveCam, the editor opened on that camera, and Windows
  bugchecked within about 30 s: 0x13A KERNEL_MODE_HEAP_CORRUPTION, found by the kernel's
  own heap compaction (`nt!RtlpHpVsSlotCompactChunks`).
- 12-11 21:17 the Frame Server service crashed in `intelic.dll` (0xc0000005).
- 12-11 21:59 LiveCam used in Live; 22:15 Live crashed with a null read in its own code while
  switching sets (no LiveCam frame on any thread, camera already closed); about 22:20
  bugcheck 0x3B in `Ntfs!NtfsAcquireExclusiveFcb` from `NtCreateFile` in "Ableton Plugin".
- 12-11 18:56 bugcheck 0x34 in `FLTMGR` stream context teardown. Live's log does not reach
  back far enough to say whether LiveCam ran before it.
- The Frame Server error 0x80070428 and the corrupted JUCE files below were seen the same day.

Every crash has a different victim (NTFS, filter manager, kernel heap, Live, Frame Server):
memory was being overwritten, and the damage surfaced wherever it landed. A user-mode
plugin cannot write kernel memory, so the writer is in the Intel camera stack, but LiveCam's
use triggered it: the Windows Camera app on the same camera does not crash. The Camera app,
Chrome and Teams use the capture engine with GPU frames, not a source reader with system
memory frames.

Response: capture moved to `IMFCaptureEngine` with a D3D11 device manager (GPU frames).
2026-12-12, the maintainer tested it in Live: the Logitech C925e and then the same built-in
Intel camera previewed and recorded without any crash. The USB-only guard added in between
was then removed.

## Synthetic mux test (2026-12-12)

`LiveCamTests --no-video` muxes a software-encoded 320x240 30 fps H.264 clip (one white frame
at 1.000 s) with 48 kHz and 44.1 kHz WAVs (one click at the matching time) at offsets +0.5,
0 and -0.5 s. Decoded back with Media Foundation: flash at 1.000 s, click at 1.000 s, skew
0.1 ms in all six cases. Audio ends 6 to 20 ms after the WAV's length minus the offset (AAC
frame padding). This checks the mux only, not drift between the audio interface's clock and
the PC clock over a long take.

## Build environment

- During this work the fetched JUCE checkout (`build/_deps/juce-src`) had two files corrupted
  between two builds, with unchanged timestamps (`juce_Thread.h`, `juce_Component.cpp`), and a
  delete there returned "Input/output error" once. A fresh `git checkout` of `modules`
  fixed it, and all 4217 files then matched git. Cause unknown: a scanner or a disk problem.
