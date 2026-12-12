# TODO

- Test in Live (see the checks in the last report): load, pass-through null test, AutoRec on
  Arrangement Record, Session record, count-in, punch in, sample rate change, project reload.
- Show the engine's dropped frame count (`EngineMailbox::droppedFrames`) in the take's .log.
- Long takes: measure drift between the audio interface clock and the video clock (the mux
  aligns the start only).
- Automated test for Settings > "Keep WAV and log" off (needs a camera or a fake video take).
- Start the H.264 encoder before the first take so the first take does not start 0.5 s late.
- Video finalize blocks the next take's start on the camera thread. Finalize on another thread.
- macOS: AVFoundation capture behind the same `VideoCapture` interface, plus AU.
- AAX (experimental): load it in Pro Tools Developer and check pass-through, AutoRec and a
  take. Release Pro Tools needs PACE signing (an iLok/PACE developer account and wraptool).
- Hot-plug: the device list refreshes only when the editor opens or the camera menu is used.
- Check whether the MP4 frame padding seen in FACTS is the encoder or the reader.
- Test background AutoRec in Live: window closed, folder chosen, AutoRec on Record; also with
  no chosen folder (status pill error), closing the window mid-take, opening it mid-take.
- 4K capture (branch 4k-capture): list each camera's formats (size, fps, subtype) in
  `DawCamTests --list-cameras` and record them in FACTS. Check which subtype the cameras give
  at 4K (MJPG costs CPU to decode). Measure CPU and `EngineMailbox::droppedFrames` at 1080p
  and 4K. Maybe a resolution choice in Settings (Auto/1080p/4K). Scale the preview on the GPU
  instead of reading back 10 frames a second.
