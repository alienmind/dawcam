# TODO

- Test in Live (see the checks in the last report): load, pass-through null test, AutoRec on
  Arrangement Record, Session record, count-in, punch in, sample rate change, project reload.
- Muxed MP4 (H.264 + AAC or PCM) through a second `IMFSinkWriter` stream fed from the WAV
  writer thread. Only after the two-file version is confirmed in Live.
- Start the H.264 encoder before the first take so the first take does not start 0.5 s late.
- Video finalize blocks the next take's start on the camera thread. Finalize on another thread.
- macOS: AVFoundation capture behind the same `VideoCapture` interface, plus AU.
- Hot-plug: the device list refreshes only when the editor opens or the camera menu is used.
- Check whether the MP4 frame padding seen in FACTS is the encoder or the reader.
