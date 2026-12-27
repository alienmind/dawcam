# Promo video

A YouTube ad for DAWCam, built from a real performance recorded with DAWCam itself.

Status (2026-12-12): published. The ad is public on the AlienMind channel as "DAWCam promo":
https://youtu.be/FUtRxhM37O4 (the third render; the maintainer approved it as the real ad).
The picture and the music are an existing performance from the AlienMind channel ("2026.06 -
Dark Cyber Jam", downloaded from YouTube Studio at 720p, from 110 s). The DAWCam window, the
master bus row, the chips and the file card are drawn by the composition. Voice by ElevenLabs
(voice below). About 42 s, 1920x1080. The upload is a 1.5 Mbit/s encode of the render: the
browser upload takes at most 10 MB.

Build it:

```
cd video
pnpm install
# the performance as tmp/promo/source/performance.mp4, doc/logo.jpg as tmp/promo/logo.jpg
node --env-file=../../strdltn/.env scripts/make_voice_elevenlabs.mjs
pnpm render            # tmp/promo/out/promo.mp4, 16:9 for YouTube
pnpm render:vertical   # tmp/promo/out/dawcam-promo-vertical.mp4, 9:16 for Instagram and Shorts
```

The 9:16 cut (`PromoVertical`, 1080x1920) is the same composition, scenes, voice and captions.
`useVertical()` in `src/Promo.tsx` moves the overlays: captions and cards stay out of the top
250 px and the bottom 400 px, where Instagram draws its own buttons and text, and the plugin
window is 1.5 times larger.

`pnpm studio` previews it. The `Contact` composition renders a contact sheet of the performance
to pick `performanceStart` in `script.json`.

## The video of 0.8.0

Published 2026-12-27: https://youtu.be/PYXN-_b4YAY, uploaded by hand from the full-quality render.

The published ad, made again with the windows of 0.8.0, then the Takes tab and DAWCam Editor. It says
what DAWCam is and what it does, names no DAW, and starts from no problem (the maintainer, 2026-12-26).
The lines are in `video/script-0.8.0.json`, the composition is `Promo8` (`src/Promo8.tsx`), and its
files go to `tmp/promo8/`.

The windows are the real ones. `DawCamSnapshot --video` draws them, with no camera and no window
on the screen, while they record, rename, extract, line up and render takes cut from the performance.
The clip after "Render" is the file that this render made. The host is the screen capture of the
published ad. Play and Stop are drawn. Only the folder's name is replaced, so no private path shows.

```
cmake --build build --config Release --target DawCamSnapshot
cd video
# also: performance.mp4, daw.mp4 and background.wav in tmp/promo8/source/, tmp/promo8/logo.jpg, and Inter in tmp/promo8/fonts/
node --env-file=../../strdltn/.env scripts/make_voice_elevenlabs.mjs promo8
pnpm shots8            # the pictures, some minutes
pnpm render8           # tmp/promo8/out/dawcam-0.8.0.mp4
```

## Decisions

- **The basis is the maintainer's own performance.** First an original live performance, music
  and all, recorded by DAWCam: its MP4 is the main picture and its audio is the soundtrack. The
  rest of the video is built around that take. No third-party music, nothing to license.
- **Voice:** ElevenLabs with the maintainer's voice `vOTTZfWBDafA5FKkGZ5c`, as for [str]dltn
  (`../strdltn/doc/VIDEO.md`, "ElevenLabs voice").
- **Landing page:** https://www.alienmind.eu/dawcam/index.html (the ad's link and end card).
- **Any DAW.** The video, captions and voice name no DAW. No host logo or name on screen in
  close-ups; crop or blur the host's title bar if it shows one.
- Written **DAWCam** in captions, titles and the end card.
- Work happens on the `video` branch.
- **It opens by saying what DAWCam is:** "DAWCam is a DAW plugin that lets you record your
  jams, and keeps the video in sync." (the maintainer, 2026-12-12).
- **DAWCam is said "dahw-cam"**: one word, two syllables, DAW not spelled out. DAW alone is
  "dahw" too. `SAY` in `scripts/make_voice_elevenlabs.mjs` respells them for the voice;
  captions keep the written line.
- **Captions follow the voice**, one sentence at a time, timed from ElevenLabs' character
  alignment (`captions.json`, written by the voice step).
- The published ad has no face on screen (the performance shows hands and gear).

## What is reused from [str]dltn

`../strdltn/video/` has the pieces, ported there from MuseColor:

| Piece | Reuse |
|---|---|
| `script.json`, one block per scene | Same format: line, what the screen shows, zoom target |
| `scripts/make_voice_elevenlabs.mjs` | As is; one WAV per scene, `durations.json` |
| Remotion (`src/Take.tsx`, `Promo.tsx`, `Root.tsx`) | Composition, camera eases, captions, cursor rings, end card, voice ducking |
| `video.config.json` | Same fields: voice, size, fps |

Not reused: the scripted capture. [str]dltn drives VS Code through the Chrome DevTools Protocol.
A DAW and a JUCE plugin window are native windows, so the screen part is performed by hand and
recorded, not scripted.

## A later version: recording session (maintainer)

Not needed for the published ad. This is the plan for a version shot with DAWCam itself.

One session at the desk. Three things record at once:

1. **The DAWCam take** of the performance, with Settings > "Keep the lossless audio" on. Gives
   the face video, the master audio (WAV, bit exact) and the `.log` with the A/V offset.
2. **A screen recording** of the DAW with the DAWCam window open: ffmpeg `gdigrab` or OBS, with
   system audio. It must not open the webcam: DAWCam holds it, and most cameras serve one app.
3. **A click log**: `video/scripts/clicks.py` writes each mouse press and the DAWCam window's
   rectangle with a QPC time, so the composition can draw rings and zoom on the plugin.

`video/scripts/capture.ps1` starts and stops 2 and 3 together. The performance can be one long
take or one take per scene; nothing needs exact timing, the edit fits each scene to its line.

## Sync

`video/scripts/sync.py` cross-correlates the screen recording's audio with the DAWCam WAV and
writes the offset to `tmp/promo/sync.json`. No clap needed. The composition shifts the screen
recording by it, so the DAWCam picture, the screen and the music line up.

## Ad structure (about 40 s)

16:9 1080p master. A 6 s bumper and a 9:16 cut for Shorts come from the same composition.

Planned for the recorded version. The published ad's lines are in `video/script.json`.

| # | Shot | Voice (plan) |
|---|---|---|
| 01-hook | The performance, DAWCam picture over the screen | "Your set. Your face. One file." |
| 02-insert | DAWCam dropped on the master bus | "Put DAWCam at the end of your master." |
| 03-camera | Window opens, preview, camera picked | "Pick a camera." |
| 04-autorec | Play or record in the DAW, the red ring comes on | "Hit play. It records with you." |
| 05-perform | The performance, cuts between screen and DAWCam picture | none, music up |
| 06-settings | Settings: quality, lossless ALAC | "Up to 4K video, and lossless audio if you want it." |
| 07-saved | Stop, "Saved dawcam_...", the folder, the MP4 plays | "Stop. It is already one MP4, in sync." |
| 08-end | End card: new logo, "Free and open source. VST3 for Windows.", landing page | "DAWCam. Free, at alienmind dot e u." |

Rewrite the lines as speech before voicing ([str]dltn's narration was found robotic for its
sentences, not the voice).

## Layout

As in [str]dltn: `video/` with its own `package.json`, outside the plugin build. Every generated
file under `tmp/promo/` (gitignored).

| In git | What |
|---|---|
| `video/script.json` | Scenes: id, voice line, shot, zoom target, which source (screen or DAWCam) |
| `video/video.config.json` | Voice, size, fps, paths of the performance files |
| `video/scripts/` | `capture.ps1`, `clicks.py`, `sync.py`, voice generation |
| `video/src/` | Remotion composition |

## Steps

1. Maintainer records the performance (above). Files go to `tmp/promo/source/`.
2. `sync.py`, then check the offset on a draft.
3. Pick the in and out points of each scene in `script.json` from the recordings.
4. Voice per scene; scene length = voice + about 0.7 s, except 05-perform.
5. Draft render at 960x540, review with the maintainer.
6. Final 1920x1080, then the bumper and the vertical cut.

## Open questions

- Upload target and length limits for the ad formats picked (skippable in-stream, bumper,
  Shorts).
