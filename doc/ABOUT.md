---
title: "DAWCam"
---

# DAWCam

![DAWCam](logo.jpg)

An audio plugin that records your webcam together with the audio of your set. Put it at the
end of the master bus in Ableton Live (or any VST3 host), open its window, press Play, and
each take is saved as one MP4 with video and audio, already in sync.

[Source on GitHub](https://github.com/alienmind/dawcam)

## What it does

- Passes the audio through untouched, with zero added latency.
- Records the webcam as H.264 (up to 3840x2160) and adds the audio through the plugin to the
  same MP4, aligned to the measured start offset (checked within 0.1 ms in automated tests).
- AutoRec follows the transport: Play (default) or Live's Arrangement Record. Rec works by hand.
- In Ableton Live, takes go next to the open set, in `<set folder>\DawCam`.
- By default nothing records in the background: the camera is only on while the plugin window
  is open. An opt-in setting lets AutoRec record with the window closed.

## Settings

- **Save the MP4** (on by default), or record audio only.
- **Keep the lossless audio**: also keep the 32-bit float WAV and a take report (off by default).
- **Video quality**: Standard, High or Max.
- **MP4 audio**: AAC 192 kbit/s, or lossless ALAC 24-bit at any sample rate.

## Formats

- **VST3** on Windows, tested in Ableton Live 12.
- **AAX: experimental.** It builds, but it has never run in Pro Tools, and it is not
  PACE-signed, so only Pro Tools Developer can load it.
- macOS (VST3 and AU) is planned.

DAWCam is the native successor of the [M4L LiveCam](/m4l-livecam/index.html) Max for Live
device, which can only record video.
