# TODO

- Takes screen in DawCam Editor: list the takes of a folder (the set's DawCam folder by default)
  with length, size and whether a WAV is kept, and basic operations on one: extract the audio
  from the MP4 to a WAV (for takes saved without "Keep the lossless audio"; the result is the
  decoded AAC, not the original), open, rename, show in Explorer, delete to the Recycle Bin.
  Asked after a take whose WAV was deleted was needed (2026-12-20).

- Remember the last chosen camera globally (a `juce::PropertiesFile` in the user's app data),
  and use it when a set has none saved: a new set or a new instance opens the first camera,
  usually the built-in one. The per-set camera (`cameraProperty`) still wins.

- Test in Live (see the checks in the last report): load, pass-through null test, AutoRec on
  Arrangement Record, Session record, count-in, punch in, sample rate change, project reload.
- Show the engine's dropped frame count (`EngineMailbox::droppedFrames`) in the take's .log.
- Long takes: measure drift between the audio interface clock and the video clock (the mux
  aligns the start only).
- Automated test for Settings > "Keep WAV and log" off (needs a camera or a fake video take).
- Start the H.264 encoder before the first take so the first take does not start 0.5 s late.
- Video finalize blocks the next take's start on the camera thread. Finalize on another thread.
- macOS: AVFoundation capture behind the same `VideoCapture` interface, and a muxer
  (AVAssetWriter). The macOS builds have never run on a Mac: load VST3 and AU in Live, check
  pass-through and a WAV take.
- macOS: Live set folder. `TakeFiles::liveSetFolder` looks for Log.txt under
  `~/Library/Ableton`; on macOS Live keeps it elsewhere (check where before changing it).
- macOS: Developer ID signing and notarization, so users do not need `xattr`.
- AAX (experimental): load it in Pro Tools Developer and check pass-through, AutoRec and a
  take. Release Pro Tools needs PACE signing (an iLok/PACE developer account and wraptool).
- Hot-plug: the device list refreshes only when the editor opens or the camera menu is used.
- Check whether the MP4 frame padding seen in FACTS is the encoder or the reader.
- Installers (installer/): run the Windows installer on a clean Windows (all users and only
  for me), run the macOS pkg on a Mac, run install.sh on a Linux host once a Linux build exists.
- Sign the Windows installer (SmartScreen) and sign and notarize the macOS pkg (Gatekeeper).
- Test background AutoRec in Live: window closed, folder chosen, AutoRec on Record; also with
  no chosen folder (status pill error), closing the window mid-take, opening it mid-take.
- 4K capture: list each camera's formats (size, fps, subtype) in `DawCamTests --list-cameras`
  and record them in FACTS. Check which subtype the cameras give at 4K (MJPG costs CPU to
  decode). Measure CPU and `EngineMailbox::droppedFrames` at 1080p and 4K. Maybe a resolution
  choice in Settings (Auto/1080p/4K). Scale the preview on the GPU instead of reading back 10
  frames a second.
- DawCam Editor: test with real takes (1080p and 4K, the render time, a swap with a DAW render,
  the edit button from Live, "Open each take"). Sound in the preview. Remember the last title
  position and picture between takes. macOS version (AVFoundation).
- Take names from the window title: check REAPER, Cubase, Bitwig and FL Studio titles (only
  Live's was seen) and a Save As in Live.
- Promo video (`doc/VIDEO.md`): the ad is published, and the 9:16 cut is rendered for Instagram
  and Shorts. Left: the 6 s bumper.
