// The promo (video/script.json): an existing performance video under the whole ad, its sound as the music
// bed stepping back while the voice speaks, and a drawn DAWCam window, captions and an end card over it.
// A later recorded version (doc/VIDEO.md) could bring a real plugin window and a DAWCam take instead.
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
  overlay: Overlay;
  /** Centre x, centre y (0..1 of the picture), scale at the start, scale at the end. */
  zoom: [number, number, number, number] | null;
}

// A type alias, not an interface: Remotion wants props assignable to Record<string, unknown>.
export type PromoProps = {
  scenes: SceneData[];
  /** Seconds into the performance where the ad starts. */
  performanceStart: number;
};

const VOICE_DELAY = 0.3; // seconds of picture before a line starts
// The performance's level: up where nobody speaks, down under the voice, with 0.25 s ramps.
const MUSIC = { open: 0.85, underVoice: 0.18 };
const FONT = 'Inter, "Segoe UI", system-ui, sans-serif';
const ACCENT = '#ff3b4f';
const TAKE_NAME = 'dawcam_20261212_214500';

/**
 * True in a portrait frame (the 1080x1920 cut for Instagram Reels, Stories and Shorts). There the app's own buttons
 * and text cover about the top 250 px and the bottom 400 px, so captions and cards stay between.
 */
const useVertical = () => {
  const { width, height } = useVideoConfig();
  return height > width;
};

const ease = (t: number) => (t < 0.5 ? 2 * t * t : 1 - (-2 * t + 2) ** 2 / 2);
const clamp = { extrapolateLeft: 'clamp', extrapolateRight: 'clamp' } as const;

export const Promo = ({ scenes, performanceStart }: PromoProps) => {
  const frame = useCurrentFrame();
  const { fps, durationInFrames } = useVideoConfig();

  const voiced = scenes.filter((s) => s.voiceSeconds > 0);
  const windows = voiced.map((s) => [s.from / fps + VOICE_DELAY, s.from / fps + VOICE_DELAY + s.voiceSeconds] as const);
  const ramp = 0.25;
  const duck = (t: number, [a, b]: readonly [number, number]) => Math.min(1, Math.max(0, Math.min((t - (a - ramp)) / ramp, (b + ramp - t) / ramp)));
  const musicVolume = (f: number) => {
    const t = f / fps;
    const under = Math.max(0, ...windows.map((w) => duck(t, w)));
    const v = MUSIC.open + (MUSIC.underVoice - MUSIC.open) * under;
    return Math.max(0, v * Math.min(1, t / 0.6, (durationInFrames / fps - t) / 1.8));
  };

  // The camera on the performance: each scene eases from its start scale to its end scale around its centre.
  const scene = scenes.find((s) => frame >= s.from && frame < s.from + s.frames) ?? scenes[scenes.length - 1];
  const zoomed = scene?.zoom ?? [...scenes].reverse().find((s) => s.zoom)?.zoom ?? [0.5, 0.5, 1, 1];
  const p = scene ? ease(Math.min(1, (frame - scene.from) / Math.max(1, scene.frames))) : 0;
  const [cx, cy, s0, s1] = zoomed;
  const scale = scene?.zoom ? s0 + (s1 - s0) * p : s1;

  return (
    <AbsoluteFill style={{ backgroundColor: '#0a0a0a' }}>
      <AbsoluteFill style={{ transform: `scale(${scale})`, transformOrigin: `${cx * 100}% ${cy * 100}%` }}>
        <OffthreadVideo src={staticFile(config.performance)} startFrom={Math.round(performanceStart * fps)} muted style={{ width: '100%', height: '100%', objectFit: 'cover' }} />
      </AbsoluteFill>
      {/* A soft vignette so the white captions and the window read on a bright studio. */}
      <AbsoluteFill style={{ background: 'radial-gradient(ellipse at 50% 45%, rgba(0,0,0,0) 45%, rgba(0,0,0,.55) 100%)' }} />

      {scenes.map((s) => (
        <Sequence key={s.id} from={s.from} durationInFrames={s.frames}>
          <SceneOverlay scene={s} performanceStart={performanceStart} />
          {s.overlay !== 'end' && s.cues.length ? <Caption cues={s.cues} /> : null}
          {s.voiceSeconds > 0 ? (
            <Sequence from={Math.round(VOICE_DELAY * fps)}>
              <Audio src={staticFile(`voice/${config.voice}/${s.id}.wav`)} />
            </Sequence>
          ) : null}
        </Sequence>
      ))}

      <Audio src={staticFile(config.performance)} startFrom={Math.round(performanceStart * fps)} volume={musicVolume} />
    </AbsoluteFill>
  );
};

const SceneOverlay = ({ scene, performanceStart }: { scene: SceneData; performanceStart: number }) => {
  switch (scene.overlay) {
    case 'title':
      return <Title frames={scene.frames} />;
    case 'insert':
      return (
        <>
          <Chain />
          <PluginWindow scene={scene} performanceStart={performanceStart} status="ready" enter />
        </>
      );
    case 'rec':
      return <PluginWindow scene={scene} performanceStart={performanceStart} status="rec" />;
    case 'quality':
      return (
        <>
          <Chips />
          <PluginWindow scene={scene} performanceStart={performanceStart} status="rec" />
        </>
      );
    case 'saved':
      return (
        <>
          <FileCard />
          <PluginWindow scene={scene} performanceStart={performanceStart} status="saved" exit />
        </>
      );
    case 'end':
      return <EndCard frames={scene.frames} />;
    default:
      return null;
  }
};

const Title = ({ frames }: { frames: number }) => {
  const frame = useCurrentFrame();
  const a = interpolate(frame, [4, 22], [0, 1], clamp);
  const out = interpolate(frame, [frames - 12, frames], [1, 0], clamp);
  const v = useVertical();
  return (
    <AbsoluteFill style={{ justifyContent: 'center', alignItems: v ? 'center' : 'flex-start', textAlign: v ? 'center' : 'left', padding: v ? '0 70px 300px' : '0 140px', fontFamily: FONT, color: '#fff', opacity: a * out }}>
      <div style={{ fontSize: 150, fontWeight: 800, letterSpacing: -4, transform: `translateY(${(1 - a) * 24}px)`, textShadow: '0 6px 40px rgba(0,0,0,.6)' }}>
        DAW<span style={{ color: ACCENT }}>Cam</span>
      </div>
      <div style={{ fontSize: v ? 46 : 40, fontWeight: 500, opacity: 0.92, marginTop: 4, textWrap: 'balance', textShadow: '0 2px 16px rgba(0,0,0,.7)' }}>A DAW plugin that records your jams, video in sync.</div>
    </AbsoluteFill>
  );
};

/** The master bus as a row of slots; DAWCam drops into the last one. No host is named or drawn. */
const Chain = () => {
  const frame = useCurrentFrame();
  const drop = interpolate(frame, [12, 30], [0, 1], clamp);
  const v = useVertical();
  const slot = (label: string, on = false, style: React.CSSProperties = {}) => (
    <div
      style={{
        padding: v ? '12px 18px' : '14px 26px',
        borderRadius: 12,
        background: on ? ACCENT : 'rgba(20,22,28,.88)',
        border: on ? 'none' : '1px solid rgba(255,255,255,.18)',
        color: '#fff',
        fontSize: v ? 26 : 30,
        fontWeight: on ? 700 : 500,
        ...style,
      }}
    >
      {label}
    </div>
  );
  return (
    <AbsoluteFill style={{ alignItems: v ? 'center' : 'flex-start', justifyContent: 'flex-start', padding: v ? '280px 40px' : '70px 90px', fontFamily: FONT }}>
      <div style={{ display: 'flex', alignItems: 'center', gap: v ? 10 : 14 }}>
        <div style={{ color: '#fff', fontSize: v ? 24 : 28, fontWeight: 700, opacity: 0.85, marginRight: v ? 2 : 8, textShadow: '0 2px 10px #000' }}>MASTER</div>
        {slot('EQ')}
        {slot('Compressor')}
        {slot('Limiter')}
        {slot('DAWCam', true, { opacity: drop, transform: `translateY(${(1 - drop) * -40}px)` })}
      </div>
    </AbsoluteFill>
  );
};

/** A drawn DAWCam window: the camera preview (the same performance), the status pill and the AutoRec row. */
const PluginWindow = ({ scene, performanceStart, status, enter, exit }: { scene: SceneData; performanceStart: number; status: 'ready' | 'rec' | 'saved'; enter?: boolean; exit?: boolean }) => {
  const frame = useCurrentFrame();
  const { fps } = useVideoConfig();
  const inP = enter ? interpolate(frame, [0, 16], [0, 1], clamp) : 1;
  const outP = exit ? interpolate(frame, [scene.frames - 12, scene.frames], [1, 0], clamp) : 1;
  const k = ease(inP) * outP;
  const blink = Math.floor(frame / (fps * 0.5)) % 2 === 0;
  const pill =
    status === 'rec'
      ? { text: 'REC (AutoRec)', bg: ACCENT, dot: blink }
      : status === 'saved'
        ? { text: `Saved ${TAKE_NAME}`, bg: '#1f9d55', dot: false }
        : { text: 'Ready - AutoRec starts on Play', bg: 'rgba(255,255,255,.16)', dot: false };
  const W = 620;
  const H = 400;
  const v = useVertical();
  return (
    <AbsoluteFill style={{ alignItems: v ? 'center' : 'flex-end', justifyContent: 'flex-end', padding: v ? '0 0 620px 0' : '0 70px 150px 0', fontFamily: FONT }}>
      {/* Portrait: the same window, 1.5 times larger, centred above the captions. */}
      <div style={v ? { transform: 'scale(1.5)', transformOrigin: '50% 100%' } : undefined}>
      <div
        style={{
          width: W,
          height: H,
          borderRadius: 14,
          overflow: 'hidden',
          background: '#111',
          boxShadow: '0 24px 70px rgba(0,0,0,.65)',
          border: '1px solid rgba(255,255,255,.14)',
          opacity: k,
          transform: `translateY(${(1 - k) * 40}px) scale(${0.96 + 0.04 * k})`,
          position: 'relative',
        }}
      >
        <div style={{ height: 34, background: '#1c1d22', display: 'flex', alignItems: 'center', padding: '0 14px', color: '#ddd', fontSize: 17, fontWeight: 600 }}>
          DAWCam
          <span style={{ marginLeft: 'auto', fontWeight: 400, opacity: 0.6, fontSize: 15 }}>USB Camera</span>
        </div>
        <div style={{ position: 'absolute', top: 34, left: 0, width: W, height: H - 34 }}>
          {/* The preview runs in step with the big picture: same file, same time. */}
          <OffthreadVideo
            src={staticFile(config.performance)}
            startFrom={Math.round(performanceStart * fps) + scene.from}
            muted
            style={{ width: '100%', height: '100%', objectFit: 'cover' }}
          />
          <div
            style={{
              position: 'absolute',
              left: 14,
              top: 12,
              display: 'flex',
              alignItems: 'center',
              gap: 8,
              background: pill.bg,
              color: '#fff',
              padding: '6px 14px',
              borderRadius: 999,
              fontSize: 17,
              fontWeight: 700,
            }}
          >
            {status === 'rec' ? <span style={{ width: 11, height: 11, borderRadius: '50%', background: '#fff', opacity: pill.dot ? 1 : 0.25 }} /> : null}
            {pill.text}
          </div>
          <div
            style={{
              position: 'absolute',
              left: 0,
              right: 0,
              bottom: 0,
              height: 50,
              background: 'linear-gradient(transparent, rgba(0,0,0,.8))',
              display: 'flex',
              alignItems: 'center',
              gap: 14,
              padding: '0 14px',
              color: '#fff',
              fontSize: 16,
            }}
          >
            <span style={{ display: 'flex', alignItems: 'center', gap: 6 }}>
              <span style={{ width: 16, height: 16, borderRadius: 4, background: '#fff', color: '#111', fontSize: 13, lineHeight: '16px', textAlign: 'center', fontWeight: 900 }}>v</span>
              AutoRec
            </span>
            <span style={{ border: '1px solid rgba(255,255,255,.35)', borderRadius: 6, padding: '2px 10px' }}>Play</span>
            <span
              style={{
                marginLeft: 'auto',
                width: 30,
                height: 30,
                borderRadius: '50%',
                border: '2px solid #fff',
                display: 'flex',
                alignItems: 'center',
                justifyContent: 'center',
              }}
            >
              <span style={{ width: 16, height: 16, borderRadius: '50%', background: status === 'rec' ? ACCENT : 'rgba(255,255,255,.4)' }} />
            </span>
          </div>
        </div>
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
    <AbsoluteFill style={{ padding: v ? '280px 40px' : '80px 90px', alignItems: v ? 'center' : undefined, fontFamily: FONT }}>
      <div style={{ display: 'flex', gap: 18 }}>
        {chip('Up to 3840 x 2160', 10)}
        {chip('Lossless ALAC', 40)}
      </div>
    </AbsoluteFill>
  );
};

const FileCard = () => {
  const frame = useCurrentFrame();
  const a = interpolate(frame, [14, 28], [0, 1], clamp);
  const v = useVertical();
  return (
    <AbsoluteFill style={{ justifyContent: v ? 'flex-start' : 'center', alignItems: v ? 'center' : 'flex-start', padding: v ? '300px 40px 0' : '0 110px', fontFamily: FONT }}>
      <div style={{ display: 'flex', alignItems: 'center', gap: 26, padding: '26px 36px', borderRadius: 18, background: 'rgba(16,18,24,.92)', border: '1px solid rgba(255,255,255,.18)', color: '#fff', opacity: a, transform: `scale(${0.94 + 0.06 * a})`, boxShadow: '0 20px 60px rgba(0,0,0,.6)' }}>
        <div style={{ width: 84, height: 100, borderRadius: 10, background: ACCENT, display: 'flex', alignItems: 'flex-end', justifyContent: 'center', paddingBottom: 12, fontSize: 24, fontWeight: 800 }}>MP4</div>
        <div>
          <div style={{ fontSize: v ? 34 : 38, fontWeight: 700, fontFamily: 'Consolas, "Cascadia Code", monospace' }}>{TAKE_NAME}.mp4</div>
          <div style={{ fontSize: 28, opacity: 0.8, marginTop: 6 }}>Video and audio, in sync</div>
        </div>
      </div>
    </AbsoluteFill>
  );
};

/**
 * One sentence at a time, on screen from when the voice starts it to when the next starts (the last stays 0.4 s past
 * its end). Times come from ElevenLabs' character alignment (captions.json), not from the text length.
 */
const Caption = ({ cues }: { cues: Cue[] }) => {
  const frame = useCurrentFrame();
  const { fps } = useVideoConfig();
  const v = useVertical();
  const t = frame / fps - VOICE_DELAY;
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
