# Architecture

## Threads

| Thread | Owner | Does |
|---|---|---|
| Host audio thread | host | `processBlock`: reads the play head, pushes the block to `AudioCapture` |
| LiveCam audio writer | `AudioCapture` | polls the FIFOs every 5 ms, writes WAV files |
| LiveCam camera | `VideoCapture` | Media Foundation: reads frames, makes the preview, writes MP4 |
| LiveCam control | `Recorder` | polls inputs every 10 ms, starts, stops and finishes takes |
| Message thread | host | editor; reads published state, posts requests |

## Audio path

The audio thread reads one atomic word, `(sequence << 32) | takeId`, written by the control
thread. When the wanted take differs from the one it is feeding, it pushes a `switchTake` event
stamped with the current position in the sample stream, the QPC time and the host sample
position. It then copies the block into the FIFO (30 s at the host rate). At the end of the block
it stores the sequence it saw (`ackSeq`).

The writer thread always reads the sample count before looking at events. An event is pushed
before the samples it precedes, so this order guarantees the event is visible. It writes samples
up to the next event's position, applies the event, and repeats. A switch closes the current
WAV (the writer is deleted, which rewrites the header) and opens the next one.

If the FIFO is full the block is dropped and counted. The next block pushes a `gap` event and the
writer inserts that many zeros, so the WAV keeps its length and its alignment with the video.

A take can end without a switch event in two cases, both handled by `forceClose` on the writer
thread after it drains:

- it never started: the control thread asks once `ackSeq` shows the audio thread ran a whole
  block after the stop request;
- the host stopped calling `processBlock`: the control thread asks after 2 s without an ack.

## Video path

The camera thread does not exist until the editor opens. `LiveCamAudioProcessorEditor`'s
constructor calls `processor.editorOpened()`, which calls `VideoCapture::open(selectedCamera)`
(starting the thread) and `Recorder::setEditorOpen(true)`. The destructor calls
`editorClosed()`: the Recorder stops wanting a take, `VideoCapture::close()` finalizes the
active MP4 (the file is kept), fails queued takes with "camera closed", releases the camera,
shuts down Media Foundation and joins the thread, and Rec is reset. A restored state only
remembers the camera name. `startRecording` while closed fails the take at once.

The camera thread enumerates devices with `MFEnumDeviceSources`, opens one, and creates an
`IMFSourceReader` with `MF_SOURCE_READER_ENABLE_ADVANCED_VIDEO_PROCESSING`. It picks the native
type with the largest size up to 1920x1080, preferring 24 fps or more, then NV12, YUY2, MJPG,
and asks the reader for NV12 output.

Each frame:

- If the editor is open, it is turned into a preview of at most 640 pixels wide (BT.601).
- If a take is active, its timestamp is rebased to zero and it goes to an `IMFSinkWriter`
  (H.264 High profile, bitrate 0.25 bits per pixel per frame, 2 to 40 Mbit/s). The writer tries
  hardware encoders first and falls back to software.

The first frame's time is `MFSampleExtension_DeviceTimestamp` (QPC in 100 ns units) when it lies
0 to 1 s before arrival, otherwise the arrival time. The sidecar says which.

Start and stop requests are handled in order, so after a quick stop and start the camera
finalizes the first MP4 before it opens the second. The second take loses the frames during
that finalize, and its measured offset includes it.

## Takes

`Recorder` wants a take when Rec is on, or AutoRec is on and the transport matches the follow
mode. On a change it starts or stops. A stopped take goes on the `finishing` list and finishes
on its own while a new take may already be running. Once audio and video are both closed:

- shorter than 1 s (longest of audio and video): all its files are deleted;
- otherwise an empty WAV is deleted and the `.txt` is written.

A sample rate or channel change bumps `AudioCapture::formatEpoch`. The active take ends and a
new one starts if still wanted.

File names come from the start time to the second. If any of `.wav`, `.mp4`, `.txt` exists, or
the name equals the previous take's, `_2`, `_3`... is appended.
