// The promo (video/script.json): a screen capture of the host on a black desktop (source/daw.mp4). DAWCam is
// dropped on the master bus and its window opens. Its preview shows a real USB camera take (source/push.mp4), then,
// after the camera menu, the performance video; Play starts the performance's music. Captions and cards on top.
import { AbsoluteFill, Audio, Img, OffthreadVideo, Sequence, interpolate, staticFile, useCurrentFrame, useVideoConfig } from 'remotion';
import config from '../video.config.json';

type Overlay = 'title' | 'insert' | 'rec' | 'none' | 'quality' | 'saved' | 'end';

/** One caption sentence, in seconds from the start of the scene's voice. */
export type Cue = { text: string; start: number; end: number };

export interface SceneData {
  id: string;
  text: string;
  cues: Cue[];
  /** First frame of the scene on the timeline. */
  from: number;
  frames: number;
  voiceSeconds: number;
  /** Seconds of picture before the line starts. */
  voiceDelay: number;
  /** A silence cut into the voice at `at` seconds of it. */
  pause: { at: number; seconds: number } | null;
  overlay: Overlay;
  zoom: [number, number, number, number] | null;
}

// A type alias, not an interface: Remotion wants props assignable to Record<string, unknown>.
export type PromoProps = {
  scenes: SceneData[];
  /** Seconds into the performance where the music starts, on Play. */
  performanceStart: number;
};

/**
 * Music gains. Measured: the performance's music is about -9.6 dBFS RMS (a dense master), the voice about -20 in
 * the render. `alone` puts the music near -25, 5 dB over the intro bed and under the voice, `hit` a little louder
 * when Play starts it, `underVoice` about 15 dB under the voice.
 */
const MUSIC = { alone: 0.17, underVoice: 0.045, hit: 0.24 };
/** The intro bed before Play, tmp/background.wav: measured -30 dBFS RMS, left there alone and ducked about 7 dB under the voice. */
const BED = { src: 'source/background.wav', alone: 1.0, underVoice: 0.45, fadeOut: 0.3 };
/** After Stop the bed comes back from its drums (first hit measured at 3.77 s), fading in as the performance fades out. */
const BED_AFTER_STOP = { from: 3.7, fadeIn: 0.3 };
/**
 * The ending: the bed stops on the last word ("e u" starts 3.86 s into 07-end.wav, measured) and only a delay's
 * repeats go on, one every half second (a beat at 120), each `feedback` times the last. Built from delayed copies of
 * the bed that only sound after the cut, which is what a delay's wet signal does when its input stops.
 */
const LAST_WORD = 3.86;
const ECHO = { delay: 0.5, feedback: 0.55, repeats: 8, level: 0.9 };
const DUCK_ATTACK = 0.15; // seconds: the music is down before the first word
const DUCK_RELEASE = 0.45;
const FONT = 'Inter, "Segoe UI", system-ui, sans-serif';
const ACCENT = '#ff3b4f';
const TAKE_NAME = 'dawcam_20261212_201632'; // as the screen capture shows it

const useVertical = () => {
  const { width, height } = useVideoConfig();
  return height > width;
};

const ease = (t: number) => (t < 0.5 ? 2 * t * t : 1 - (-2 * t + 2) ** 2 / 2);
const clamp = { extrapolateLeft: 'clamp', extrapolateRight: 'clamp' } as const;

// ---------------------------------------------------------------------------------------------------------------
// The screen capture: 1920x1080, 60 fps, the host window in its left 930 px. All times and pixels below are the
// capture's, measured frame by frame (tmp/track). Its title bar, which names the host, is never inside a crop.
// ---------------------------------------------------------------------------------------------------------------
const CAPTURE = 'source/daw.mp4';
const PUSH = 'source/push.mp4'; // a real DAWCam take from the USB camera
const PUSH_FROM = 5; // seconds into it
const T = {
  windowOpens: 5.45,
  settings: [7.7, 9.68] as const, // the Settings page covers the preview: no overlay
  menu: [11.317, 12.183] as const, // the camera menu is open; the switch is when it closes
  builtIn: [9.68, 14.0] as const, // the built-in camera's bright picture
  rec: 17.033,
  stop: 25.0,
};
/** The DAWCam window's title bar: [capture time from which it holds, right end x, top y]. */
const WINDOW: [number, number, number][] = [
  [0, 533, 73], [14.383, 541, 75], [14.4, 549, 81], [14.417, 561, 95], [14.433, 567, 101], [14.5, 572, 107],
  [14.517, 595, 152], [14.533, 597, 161], [14.55, 600, 173], [14.567, 603, 184], [14.583, 604, 192],
  [14.6, 604, 196], [14.617, 604, 200], [14.633, 605, 206], [14.65, 604, 213], [14.667, 604, 217],
  [14.683, 606, 233], [14.7, 606, 238], [14.717, 609, 250], [14.733, 610, 254], [14.75, 610, 259],
  [14.767, 610, 260], [14.783, 612, 267], [14.8, 612, 269], [14.817, 612, 275], [14.967, 613, 276],
  [14.983, 614, 276],
];
/** The camera preview inside the window at capture time t: x, y, w, h. */
const previewAt = (t: number) => {
  let k = WINDOW[0];
  for (const w of WINDOW) if (w[0] <= t + 0.001) k = w;
  return { x: k[1] - 477, y: k[2] + 30, w: 478, h: 299 };
};
const HEADER = 30; // the preview's top strip: name, camera, icons, drawn over the picture
const HEADER_IMAGE = 'source/header.png';
const FOOTER = 36; // the bottom bar: status pill, AutoRec, Rec
const MENU = { x: 180, y: 132, w: 224, h: 51 };

/** Which part of the capture each shot shows, eased from `crop[0]` to `crop[1]` (x, y, w, h; w/h = 1.45). */
type Box = [number, number, number, number];
type Shot = { parts: [number, number][]; rate: number; crop: [Box, Box]; overlay: boolean };
const FULL: Box = [0, 30, 928, 640];
const WIN: Box = [60, 150, 800, 552];
const CLOSE: Box = [110, 250, 560, 386];
// Part starts are whole 30 fps frames, so the capture time computed below is the frame Remotion shows.
const SHOTS: Partial<Record<Overlay, Shot>> = {
  // The drag from the browser onto the master bus; the window opens on the USB camera.
  insert: { parts: [[0.2, 99]], rate: 1, crop: [FULL, FULL], overlay: true },
  // The camera menu and the switch, then the window moved, Play, REC.
  rec: { parts: [[10.9, 1.5], [422 / 30, 99]], rate: 1, crop: [FULL, WIN], overlay: true },
  // Recording: in close on the window, the host around it slowed down.
  none: { parts: [[663 / 30, 99]], rate: 0.3, crop: [WIN, CLOSE], overlay: true },
  // The Settings page, slowed to fit the line.
  quality: { parts: [[236 / 30, 99]], rate: 0.36, crop: [[0, 50, 640, 441], [0, 50, 640, 441]], overlay: false },
  // Stop, adding audio, Saved.
  saved: { parts: [[717 / 30, 99]], rate: 1, crop: [CLOSE, WIN], overlay: true },
};

/** Frames from the scene's start to the capture time `t`, within `shot` (null if the shot never shows it). */
const frameOfCapture = (shot: Shot, t: number, fps: number) => {
  let from = 0;
  for (const [start, seconds] of shot.parts) {
    if (t >= start && t < start + seconds * shot.rate) return Math.round(from + ((t - start) / shot.rate) * fps);
    from += seconds * fps;
  }
  return null;
};

export const Promo = ({ scenes, performanceStart }: PromoProps) => {
  const frame = useCurrentFrame();
  const { fps } = useVideoConfig();

  // The take's clock: Play (REC) and Stop on the timeline.
  const recScene = scenes.find((s) => s.overlay === 'rec');
  const savedScene = scenes.find((s) => s.overlay === 'saved');
  const recFrame = recScene ? recScene.from + (frameOfCapture(SHOTS.rec!, T.rec, fps) ?? 0) : 0;
  const stopFrame = savedScene ? savedScene.from + (frameOfCapture(SHOTS.saved!, T.stop, fps) ?? 0) : 0;
  const switchFrame = recScene ? recScene.from + (frameOfCapture(SHOTS.rec!, T.menu[1], fps) ?? 0) : 0;

  const voiced = scenes.filter((s) => s.voiceSeconds > 0);
  const windows = voiced.flatMap((s) => {
    const a = s.from / fps + s.voiceDelay;
    if (!s.pause) return [[a, a + s.voiceSeconds] as const];
    return [[a, a + s.pause.at] as const, [a + s.pause.at + s.pause.seconds, a + s.voiceSeconds + s.pause.seconds] as const];
  });
  // 1 while the voice speaks, with a fast attack before a line and a slower release after it.
  const speaking = (t: number) =>
    Math.max(0, ...windows.map(([a, b]) => Math.min(1, Math.max(0, Math.min((t - (a - DUCK_ATTACK)) / DUCK_ATTACK, (b + DUCK_RELEASE - t) / DUCK_RELEASE)))));
  const recT = recFrame / fps;
  const stopT = stopFrame / fps;
  // Relative to the music's Sequence, which starts on REC.
  const musicVolume = (f: number) => {
    const t = recT + f / fps;
    const base = MUSIC.alone + (MUSIC.hit - MUSIC.alone) * interpolate(t - recT, [0.8, 2.5], [1, 0], clamp);
    const v = base + (MUSIC.underVoice - base) * speaking(t);
    return v * interpolate(t, [stopT, stopT + 0.25], [1, 0], clamp);
  };
  // The bed runs from the first frame and fades out as Play starts the performance.
  const bedVolume = (f: number) => {
    const t = f / fps;
    const v = BED.alone + (BED.underVoice - BED.alone) * speaking(t);
    return v * interpolate(t, [recT - BED.fadeOut, recT], [1, 0], clamp);
  };
  const last = scenes[scenes.length - 1];
  const cutT = last ? last.from / fps + last.voiceDelay + LAST_WORD : Infinity;
  const ramp = 0.03;
  // Relative to the after-Stop Sequences: f is a frame of the bed's own clock, which starts on Stop.
  const bedAfterStopVolume = (f: number) => {
    const t = stopT + f / fps;
    const v = BED.alone + (BED.underVoice - BED.alone) * speaking(t);
    return v * interpolate(t, [stopT, stopT + BED_AFTER_STOP.fadeIn], [0, 1], clamp) * interpolate(t, [cutT - ramp, cutT], [1, 0], clamp);
  };
  // Repeat k plays the bed k delays late, only for what the bed played before the cut, and only after the cut.
  const echoVolume = (k: number) => (f: number) => {
    const t = stopT + f / fps;
    const heard = t + k * ECHO.delay;
    return ECHO.level * Math.pow(ECHO.feedback, k - 1)
      * interpolate(t, [cutT - ramp, cutT], [1, 0], clamp)
      * interpolate(heard, [cutT - ramp, cutT], [0, 1], clamp);
  };

  return (
    <AbsoluteFill style={{ backgroundColor: '#000' }}>
      {scenes.map((s) => (
        <Sequence key={s.id} from={s.from} durationInFrames={s.frames}>
          <SceneOverlay scene={s} performanceStart={performanceStart} recFrame={recFrame} switchFrame={switchFrame} />
          {s.overlay !== 'end' && s.cues.length ? <Caption cues={s.cues} pause={s.pause} delay={s.voiceDelay} /> : null}
          {s.voiceSeconds > 0 && !s.pause ? (
            <Sequence from={Math.round(s.voiceDelay * fps)}>
              <Audio src={staticFile(`voice/${config.voice}/${s.id}.wav`)} />
            </Sequence>
          ) : null}
          {s.voiceSeconds > 0 && s.pause ? (
            <>
              <Sequence from={Math.round(s.voiceDelay * fps)} durationInFrames={Math.round(s.pause.at * fps)}>
                <Audio src={staticFile(`voice/${config.voice}/${s.id}.wav`)} />
              </Sequence>
              <Sequence from={Math.round((s.voiceDelay + s.pause.at + s.pause.seconds) * fps)}>
                <Audio src={staticFile(`voice/${config.voice}/${s.id}.wav`)} startFrom={Math.round(s.pause.at * fps)} />
              </Sequence>
            </>
          ) : null}
        </Sequence>
      ))}

      {recScene ? (
        <Sequence from={0} durationInFrames={Math.max(1, recFrame)}>
          <Audio src={staticFile(BED.src)} volume={bedVolume} />
        </Sequence>
      ) : null}

      {savedScene ? (
        <>
          <Sequence from={stopFrame}>
            <Audio src={staticFile(BED.src)} startFrom={Math.round(BED_AFTER_STOP.from * fps)} volume={bedAfterStopVolume} />
          </Sequence>
          {Array.from({ length: ECHO.repeats }, (_, i) => i + 1).map((k) => (
            <Sequence key={`echo${k}`} from={stopFrame + Math.round(k * ECHO.delay * fps)}>
              <Audio src={staticFile(BED.src)} startFrom={Math.round(BED_AFTER_STOP.from * fps)} volume={echoVolume(k)} />
            </Sequence>
          ))}
        </>
      ) : null}

      {/* The music is the performance's sound, from Play to Stop, in step with the preview. */}
      {recScene ? (
        <Sequence from={recFrame} durationInFrames={Math.max(1, stopFrame - recFrame + Math.round(0.3 * fps))}>
          <Audio src={staticFile(config.performance)} startFrom={Math.round(performanceStart * fps)} volume={musicVolume} />
        </Sequence>
      ) : null}
    </AbsoluteFill>
  );
};

type Clocks = { performanceStart: number; recFrame: number; switchFrame: number };

const SceneOverlay = ({ scene, ...clocks }: { scene: SceneData } & Clocks) => {
  const shot = SHOTS[scene.overlay];
  switch (scene.overlay) {
    case 'title':
      return <Title frames={scene.frames} />;
    case 'end':
      return <EndCard frames={scene.frames} />;
    default:
      return shot ? (
        <>
          <Screen scene={scene} shot={shot} enter={scene.overlay === 'insert'} exit={scene.overlay === 'saved'} {...clocks} />
          {scene.overlay === 'quality' ? <Chips /> : null}
          {scene.overlay === 'saved' ? <FileCard /> : null}
        </>
      ) : null;
  }
};

const Title = ({ frames }: { frames: number }) => {
  const frame = useCurrentFrame();
  const a = interpolate(frame, [4, 22], [0, 1], clamp);
  const out = interpolate(frame, [frames - 12, frames], [1, 0], clamp);
  const v = useVertical();
  return (
    <AbsoluteFill style={{ justifyContent: 'center', alignItems: 'center', textAlign: 'center', padding: v ? '0 70px 300px' : '0 140px 80px', fontFamily: FONT, color: '#fff', opacity: a * out }}>
      <div style={{ fontSize: 150, fontWeight: 800, letterSpacing: -4, transform: `translateY(${(1 - a) * 24}px)` }}>
        DAW<span style={{ color: ACCENT }}>Cam</span>
      </div>
      <div style={{ fontSize: v ? 46 : 40, fontWeight: 500, opacity: 0.92, marginTop: 4, textWrap: 'balance' }}>A DAW plugin that records your jams, video in sync.</div>
    </AbsoluteFill>
  );
};

/** One piece of the capture, clipped to a rectangle (capture pixels). */
const CapturePiece = ({ startFrom, rate, clip }: { startFrom: number; rate: number; clip?: { x: number; y: number; w: number; h: number } }) => (
  <OffthreadVideo
    src={staticFile(CAPTURE)}
    startFrom={startFrom}
    playbackRate={rate}
    muted
    style={{
      position: 'absolute',
      left: 0,
      top: 0,
      width: 1920,
      height: 1080,
      maxWidth: 'none',
      clipPath: clip ? `inset(${clip.y}px ${1920 - clip.x - clip.w}px ${1080 - clip.y - clip.h}px ${clip.x}px)` : undefined,
    }}
  />
);

const Screen = ({ scene, shot, enter, exit, performanceStart, recFrame, switchFrame }: { scene: SceneData; shot: Shot; enter?: boolean; exit?: boolean } & Clocks) => {
  const frame = useCurrentFrame();
  const { fps } = useVideoConfig();
  const v = useVertical();
  const inP = enter ? interpolate(frame, [0, 14], [0, 1], clamp) : 1;
  const outP = exit ? interpolate(frame, [scene.frames - 12, scene.frames], [1, 0], clamp) : 1;
  const k = ease(inP) * outP;

  // The stage: the shot's crop scaled into a fixed box.
  const BW = v ? 1040 : 1305;
  const BH = Math.round(BW / 1.45);
  const p = ease(Math.min(1, frame / Math.max(1, scene.frames)));
  const [a, b] = shot.crop;
  const [cx, cy, cw] = a.map((x, i) => x + (b[i] - x) * p);
  const z = BW / cw;

  // Which part plays now, and the capture time on screen.
  let partFrom = 0;
  let part = shot.parts[shot.parts.length - 1];
  for (let i = 0; i < shot.parts.length; i++) {
    const len = Math.round(shot.parts[i][1] * fps);
    if (i === shot.parts.length - 1 || frame < partFrom + len) {
      part = shot.parts[i];
      break;
    }
    partFrom += len;
  }
  const startFrom = Math.round(part[0] * fps); // part starts are whole frames at 30 fps
  const t = startFrom / fps + ((frame - partFrom) / fps) * shot.rate;
  const pv = previewAt(t);
  const inSettings = t >= T.settings[0] && t < T.settings[1];
  const showOverlay = shot.overlay && t >= T.windowOpens && !inSettings;
  const performance = t >= T.menu[1];
  const menuOpen = t >= T.menu[0] && t < T.menu[1];
  const global = scene.from + frame; // timeline frame

  return (
    <AbsoluteFill style={{ alignItems: 'center', justifyContent: 'flex-start', paddingTop: v ? 600 : 40 }}>
      <div
        style={{
          width: BW,
          height: BH,
          position: 'relative',
          overflow: 'hidden',
          borderRadius: 10,
          opacity: k,
          transform: `scale(${0.97 + 0.03 * k})`,
          boxShadow: '0 30px 90px rgba(0,0,0,.9), 0 0 0 1px rgba(255,255,255,.08)',
        }}
      >
        <div style={{ position: 'absolute', left: -cx * z, top: -cy * z, width: 1920, height: 1080, transform: `scale(${z})`, transformOrigin: '0 0' }}>
          <Sequence from={partFrom} layout="none">
            <CapturePiece startFrom={startFrom} rate={shot.rate} />
            {showOverlay ? (
              <>
                <div style={{ position: 'absolute', left: pv.x, top: pv.y, width: pv.w, height: pv.h, overflow: 'hidden', background: '#000' }}>
                  {performance ? (
                    <OffthreadVideo
                      src={staticFile(config.performance)}
                      startFrom={Math.max(0, Math.round(performanceStart * fps) + (global - frame + partFrom) - recFrame)}
                      muted
                      style={{ width: '100%', height: '100%', objectFit: 'cover' }}
                    />
                  ) : (
                    <OffthreadVideo
                      src={staticFile(PUSH)}
                      startFrom={Math.round(PUSH_FROM * fps) + scene.from + partFrom}
                      muted
                      style={{ width: '100%', height: '100%', objectFit: 'cover' }}
                    />
                  )}
                </div>
                {/* The window's own text and buttons, back over the new picture. */}
                {/* The header: the window's name and icons keyed from 6.5 s (black behind them), and the camera's name as
                    text, so no strip of the capture's own camera picture shows over the new one. */}
                <div style={{ position: 'absolute', left: pv.x, top: pv.y, width: pv.w, height: HEADER, filter: 'drop-shadow(0 1px 2px rgba(0,0,0,.8))' }}>
                  <Img src={staticFile(HEADER_IMAGE)} style={{ position: 'absolute', left: 0, top: 0, width: pv.w, height: HEADER }} />
                  <div style={{ position: 'absolute', right: pv.w - 381, top: 7, fontFamily: '"Segoe UI", sans-serif', fontSize: 11.5, color: '#e6e6e6', whiteSpace: 'nowrap' }}>
                    {t >= T.menu[1] ? 'Logitech Webcam C925e' : 'Camera Sensor Front'}
                  </div>
                </div>
                <CapturePiece startFrom={startFrom} rate={shot.rate} clip={{ x: pv.x, y: pv.y + pv.h - FOOTER, w: pv.w, h: FOOTER }} />
                {menuOpen ? <CapturePiece startFrom={startFrom} rate={shot.rate} clip={MENU} /> : null}
              </>
            ) : null}
          </Sequence>
        </div>
      </div>
    </AbsoluteFill>
  );
};

const Chips = () => {
  const frame = useCurrentFrame();
  const v = useVertical();
  const chip = (text: string, delay: number) => {
    const a = interpolate(frame, [delay, delay + 12], [0, 1], clamp);
    return (
      <div style={{ padding: '16px 30px', borderRadius: 14, background: 'rgba(20,22,28,.9)', border: '1px solid rgba(255,255,255,.2)', color: '#fff', fontSize: 40, fontWeight: 700, opacity: a, transform: `translateY(${(1 - a) * 18}px)` }}>
        {text}
      </div>
    );
  };
  return (
    <AbsoluteFill style={{ padding: v ? '280px 40px' : '0 0 170px 60px', justifyContent: v ? undefined : 'flex-end', alignItems: v ? 'center' : undefined, fontFamily: FONT }}>
      <div style={{ display: 'flex', flexDirection: v ? 'row' : 'column', alignItems: 'flex-start', gap: 18 }}>
        {chip('Up to 3840 x 2160', 10)}
        {chip('Lossless ALAC', 40)}
      </div>
    </AbsoluteFill>
  );
};

const FileCard = () => {
  const frame = useCurrentFrame();
  const a = interpolate(frame, [40, 54], [0, 1], clamp); // after Saved shows in the window
  const v = useVertical();
  return (
    <AbsoluteFill style={{ justifyContent: 'flex-start', alignItems: v ? 'center' : 'flex-end', padding: v ? '300px 40px 0' : '80px 340px 0 0', fontFamily: FONT }}>
      <div style={{ display: 'flex', alignItems: 'center', gap: 26, padding: '26px 36px', borderRadius: 18, background: 'rgba(16,18,24,.92)', border: '1px solid rgba(255,255,255,.18)', color: '#fff', opacity: a, transform: `scale(${0.94 + 0.06 * a})`, boxShadow: '0 20px 60px rgba(0,0,0,.6)' }}>
        <div style={{ width: 84, height: 100, borderRadius: 10, background: ACCENT, display: 'flex', alignItems: 'flex-end', justifyContent: 'center', paddingBottom: 12, fontSize: 24, fontWeight: 800 }}>MP4</div>
        <div>
          <div style={{ fontSize: v ? 34 : 28, fontWeight: 700, fontFamily: 'Consolas, "Cascadia Code", monospace' }}>{TAKE_NAME}.mp4</div>
          <div style={{ fontSize: v ? 28 : 24, opacity: 0.8, marginTop: 6 }}>Video and audio, in sync</div>
        </div>
      </div>
    </AbsoluteFill>
  );
};

/**
 * One sentence at a time, on screen from when the voice starts it to when the next starts (the last stays 0.4 s past
 * its end). Times come from ElevenLabs' character alignment (captions.json), not from the text length.
 */
const Caption = ({ cues, pause, delay }: { cues: Cue[]; pause: SceneData['pause']; delay: number }) => {
  const frame = useCurrentFrame();
  const { fps } = useVideoConfig();
  const v = useVertical();
  const spoken = frame / fps - delay;
  // Voice time: in a pause the clock stops at `at`, so the caption before it stays; after it, it runs on.
  if (pause && spoken >= pause.at && spoken < pause.at + pause.seconds) return null; // no words: the music has it
  const t = !pause || spoken < pause.at ? spoken : spoken - pause.seconds;
  const i = cues.findIndex((c, k) => t >= c.start - 0.05 && t < (k + 1 < cues.length ? cues[k + 1].start - 0.05 : c.end + 0.4));
  if (i < 0) return null;
  const cue = cues[i];
  const appear = interpolate((t - cue.start + 0.05) * fps, [0, 5], [0, 1], clamp);
  return (
    <AbsoluteFill style={{ justifyContent: 'flex-end', alignItems: 'center', paddingBottom: v ? 430 : 60 }}>
      <div
        style={{
          fontFamily: FONT,
          fontSize: v ? 50 : 44,
          fontWeight: 600,
          color: '#fff',
          background: 'rgba(8,10,14,.82)',
          padding: '14px 30px',
          borderRadius: 16,
          maxWidth: v ? 940 : 1100,
          textAlign: 'center',
          textWrap: 'balance',
          opacity: appear,
          transform: `translateY(${(1 - appear) * 12}px)`,
        }}
      >
        {cue.text}
      </div>
    </AbsoluteFill>
  );
};

const EndCard = ({ frames }: { frames: number }) => {
  const frame = useCurrentFrame();
  const rise = interpolate(frame, [0, 14], [0, 1], clamp);
  const url = interpolate(frame, [16, 30], [0, 1], clamp);
  const fadeOut = interpolate(frame, [frames - 15, frames], [1, 0], clamp);
  const v = useVertical();
  return (
    <AbsoluteFill style={{ background: 'radial-gradient(circle at 50% 40%, #2a1418 0%, #0a0a0a 72%)', justifyContent: 'center', alignItems: 'center', textAlign: 'center', padding: v ? '0 60px 200px' : undefined, fontFamily: FONT, color: '#fff', opacity: fadeOut * rise }}>
      <Img src={staticFile('logo.jpg')} style={{ height: 440, borderRadius: 18, transform: `scale(${0.94 + 0.06 * rise})` }} />
      <div style={{ fontSize: v ? 52 : 44, fontWeight: 600, marginTop: 30, textWrap: 'balance' }}>Your webcam and your mix, recorded together</div>
      <div style={{ marginTop: 26, opacity: url, transform: `translateY(${(1 - url) * 12}px)`, textAlign: 'center' }}>
        <div style={{ fontSize: v ? 66 : 60, fontWeight: 800, color: ACCENT, fontFamily: 'Consolas, "Cascadia Code", monospace' }}>{config.url}</div>
        <div style={{ fontSize: v ? 38 : 30, marginTop: 12, opacity: 0.8, textWrap: 'balance' }}>Free and open source. VST3 for Windows. macOS on the way.</div>
      </div>
      <div style={{ position: 'absolute', bottom: v ? 420 : 26, fontSize: v ? 24 : 19, opacity: 0.5 }}>Music and performance: Dark Cyber Jam by AlienMind</div>
    </AbsoluteFill>
  );
};
