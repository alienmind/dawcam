# CLAUDE.md - working rules for agents in this repo

DAWCam is a JUCE audio plugin for the end of a master bus: VST3 on Windows now, macOS
(VST3/AU) planned. It passes audio through unchanged and
records the webcam (MP4) and the audio through it (WAV). Read `doc/ARCHITECTURE.md` for the design. This
file is only the house rules, the things not derivable from the code.

## Hard rules

1. **Never block the host's audio thread.** Nothing reached from `processBlock` may lock,
   allocate, signal an event, do file or device I/O, or wait. This is why `AudioCapture` has
   its own FIFO instead of JUCE's `ThreadedWriter`, whose `write()` signals a `WaitableEvent`
   (a `std::mutex`).
2. **Never change the main signal.** `processBlock` does not write to the buffer and the plugin
   reports zero latency.
3. **One thread per side of each FIFO.** The audio thread pushes samples and events, the writer
   thread pops them. `prepare()` may reset both sides only because the host does not call
   `processBlock` during `prepareToPlay`.
4. **All Media Foundation camera calls stay on the camera thread.** Other threads post requests.
   **Editing runs in DawCam Editor, its own process.** Decoding or re-encoding video must
   never move into the plugin; the plugin only starts the editor with a file.
   **Never affect the host's audio.** `processBlock` copies into the FIFO and returns; when the
   FIFO is full the block is dropped and replaced by silence in the file, never waited on.
   Do not change thread priorities: it could disturb Live. The audio FIFO holds 30 s so a
   starved writer loses nothing.
   **Takes end as one MP4 with audio.** The camera writes `<base>_video.mp4`; after the take
   the `DawCam mux` ThreadPool job (Source/Muxer.cpp) copies its H.264 and encodes the WAV to
   AAC into `<base>.mp4`, aligned by the measured offset, then deletes `_video.mp4`. The WAV
   is always kept. Test a mux on real files without a camera:
   `DawCamTests --mux <video.mp4> <take.wav> <offset_s> <out.mp4>`.
   **Default folder follows the Live set** via the last `Loading document` line of Live's
   Log.txt (TakeFiles::liveSetFolder). Choosing a folder by hand turns that off.
   **The camera only exists while the editor is on screen, or during a background AutoRec take.**
   No constructor, `setStateInformation` or `prepareToPlay` may open the camera or start the
   camera thread. `editorOpened()` starts it, `editorClosed()` finalizes any take, releases the
   camera and stops the thread. The one exception is opt-in: Settings > "AutoRec with the window
   closed" (off by default). Then the processor's message-thread timer opens the camera when
   AutoRec wants a take and a take folder was chosen (by hand, or a saved Live set), and closes
   it 3 s after the take. Rec never records with the editor closed.
5. **Never invent a JUCE API name or behaviour.** Read the pinned source in
   `build/_deps/juce-src/modules/`. The same goes for Media Foundation: check the SDK headers.
6. **Fail visibly.** An error the user needs goes to the editor's status line or the take's
   `.log`. `DBG` output does not exist in a Release build.
7. **Do not install the plugin unasked.** `DAWCAM_COPY_AFTER_BUILD` is OFF by default. Do not
   launch Live or the Standalone on the maintainer's machine without asking: the Standalone can
   take the audio interface and the webcam that Live needs.

## Facts that look like bugs

- Capture uses `IMFCaptureEngine` with GPU frames. Do not go back to an `IMFSourceReader`
  with system memory frames: on the built-in Intel Lunar Lake camera that crashed Windows and
  corrupted the disk (FACTS). Any change to how the camera is opened needs the maintainer's
  test before it ships.

- JUCE's `CameraDevice` is not used. On Windows it records WMV through DirectShow at a fixed
  894,960 bit/s. See `doc/FACTS.md`.
- AutoRec in `Record` mode needs playing AND recording: some hosts keep the record flag set
  while stopped.
- The Standalone has no play head, so AutoRec never fires there. Use Rec. It also mutes its
  input by default (Options > Audio/MIDI Settings), so the WAV is silent.
- The first take after loading starts its video later than its audio (about 0.5 s measured)
  because the H.264 encoder starts with it. The offset is in the `.log`.
- The H.264 file can hold more frames than the camera delivered (see FACTS). Timestamps are
  right, so players show it correctly.

## Building

```
cmake -B build -G "Visual Studio 18 2026" -A x64
cmake --build build --config Release --target DawCam_Standalone
cmake --build build --config Release --target DawCam_VST3
cmake --build build --config Release --target DawCam_AAX         # experimental, unsigned
cmake --build build --config Release --target DawCamTests
```

AAX is experimental: never run in Pro Tools, not PACE-signed. Say so wherever it is mentioned.

`DawCamTests.exe` exercises the take logic and the camera without a host. It opens the
webcam, so ask before running it while Live is open.

If the build fails inside a JUCE header, check the checkout before anything else: run
`git status` in `build/_deps/juce-src`. A corrupted file there was seen once (see FACTS).

## Asking for a test

Live is the only proof of host behaviour, and it needs a person. A clean compile proves nothing
about it. Do not claim something works unless it was seen working. Say what was verified and
how. Name the exact artefact, then a table: check number, what to do, what should happen. Then
one line on what is expected to still be broken.

## Where things go

- `doc/TODO.md` is the only list of unfinished work. Delete an item when it lands.
- `doc/ARCHITECTURE.md` holds mechanisms: threads, FIFOs, take lifecycle.
- `doc/DESIGN.md` holds the look: colours and what each means, type, shapes. Use `Source/Theme.h`,
  never a loose colour or font.
- `doc/FACTS.md` holds measurements: what JUCE, Media Foundation, cameras and hosts did.
- `README.md` is for a person deciding whether to use this.

Scratch work goes in `tmp/`, which is gitignored.

## Writing

Plain ASCII in docs, commit messages and code comments: no em dashes, en dashes, middle dots or
typographic ellipses. Short sentences and everyday words. Names and numbers stay exact.
Comments say what the code cannot: a constraint, a trap, a measured fact.

## Git

The maintainer decides when to commit, branch, push and tag. Never push or tag unasked. Use the
identity already in git config. Nothing in a commit credits an AI: no trailer, no "Generated
with" line. Commit messages are one line, `type: what changed`, no body. Types: `feat`, `fix`,
`docs`, `chore`, `test`, `refactor`.
