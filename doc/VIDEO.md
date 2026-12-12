# Promo video

A YouTube ad for DAWCam, built from a real performance recorded with DAWCam itself. Plan only:
nothing in `video/` exists yet. Status (2026-12-12): plan agreed with the maintainer.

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

## Recording session (maintainer)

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

| # | Shot | Voice (draft) |
|---|---|---|
| 01-hook | The performance, DAWCam picture over the screen | "Your set. Your face. One file." |
| 02-insert | DAWCam dropped on the master bus | "Put DAWCam at the end of your master." |
| 03-camera | Window opens, preview, camera picked | "Pick a camera." |
| 04-autorec | Play or record in the DAW, the red ring comes on | "Hit play. It records with you." |
| 05-perform | The performance, cuts between screen and DAWCam picture | none, music up |
| 06-settings | Settings: quality, lossless ALAC | "Up to 1080p. Lossless audio if you want it." |
| 07-saved | Stop, "Saved dawcam_...", the folder, the MP4 plays | "Stop. It is already one MP4, in sync." |
| 08-end | End card: new logo, "Free and open source. VST3 for Windows.", landing page | "DAWCam. Free, at alienmind dot e u." |

The voice lines are draft 1. Rewrite them as speech before voicing ([str]dltn's narration was
found robotic for its sentences, not the voice).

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
