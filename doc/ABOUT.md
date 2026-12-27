---
title: "DAWCam"
---

# DAWCam

![DAWCam](logo.jpg)

An audio plugin that records your webcam together with the audio of your set. Put it at the
end of the master bus in Ableton Live (or any VST3 host), open its window, press Play, and
each take is saved as one MP4 with video and audio, already in sync.

[Download](https://github.com/alienmind/dawcam/releases) |
[Source on GitHub](https://github.com/alienmind/dawcam)

Testing is limited to Windows for now.

<iframe src="https://www.youtube-nocookie.com/embed/PYXN-_b4YAY" title="DAWCam 0.8.0 in one minute" style="width: 100%; aspect-ratio: 16 / 9; border: 0; border-radius: 8px;" allow="encrypted-media; picture-in-picture; web-share" referrerpolicy="strict-origin-when-cross-origin" loading="lazy" allowfullscreen></iframe>

## What it does

- Passes the audio through untouched, with zero added latency.
- Records the webcam as H.264 (up to 3840x2160) and adds the audio through the plugin to the
  same MP4, aligned to the measured start offset (checked within 0.1 ms in automated tests).
- AutoRec follows the transport: Play (default) or Live's Arrangement Record. Rec works by hand.
- In Ableton Live, takes go next to the open set, in `<set folder>\DawCam`.
- By default nothing records in the background: the camera is only on while the plugin window
  is open. An opt-in setting lets AutoRec record with the window closed.

## DAWCam Editor

A small app that comes with the plugin on Windows, to finish a take without an editing program.

- **Takes** (new in 0.8.0): all the takes of a folder in one list. Extract the audio as a WAV, rename a take, or move it to
  the Recycle Bin.
- **Edit**: a title, a picture and fades. Swap the sound for a better mix, and `Find it` lines it up with the take.
- The take itself is never changed by an edit: the result is a new MP4.

## Settings

- **Save the MP4** (on by default), or record audio only.
- **Keep the lossless audio**: also keep the 32-bit float WAV and a take report (off by default).
- **Video quality**: Standard, High or Max.
- **MP4 audio**: AAC 192 kbit/s, or lossless ALAC 24-bit at any sample rate.

## Formats

- **VST3** on Windows, tested in Ableton Live 12.
- **AAX: experimental.** It builds, but it has never run in Pro Tools, and it is not
  PACE-signed, so only Pro Tools Developer can load it.
- macOS (VST3 and AU) builds record audio only, no video yet, and have never been tried on a Mac.

DAWCam is the native successor of the [M4L LiveCam](/m4l-livecam/index.html) Max for Live
device, which can only record video.
