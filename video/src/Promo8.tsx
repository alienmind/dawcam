// The promo of 0.8.0 (video/script-0.8.0.json), with tmp/promo8 as the public folder: the published ad with the
// windows of 0.8.0, then the Takes tab and DAWCam Editor. The windows are the real ones, drawn by DawCamSnapshot
// (scripts/shots.mjs). The host is the published ad's screen capture. The clip after "Render" is the file that the render made.
import { AbsoluteFill, Audio, Freeze, Img, OffthreadVideo, Sequence, continueRender, delayRender, interpolate, staticFile, useCurrentFrame, useVideoConfig } from 'remotion';
import config from '../video.config.json';
import type { Cue } from './Promo';

type Overlay = 'title' | 'insert' | 'rec' | 'perform' | 'quality' | 'saved' | 'takes' | 'edit' | 'swap' | 'render' | 'end';
export interface Scene8 {
  id: string;
  cues: Cue[];
  /** First frame of the scene on the timeline. */
  from: number;
  frames: number;
  voiceSeconds: number;
  overlay: Overlay;
}
// A type alias, not an interface: Remotion wants props assignable to Record<string, unknown>.
export type Promo8Props = { scenes: Scene8[] };

export const VOICE_DELAY = 0.25; // seconds of picture before a line
/** The rendered file plays this long after the "Render" line. */
export const RESULT_SECONDS = 4.6;
const RESULT_AFTER = 0.55; // seconds from the end of the line to the result

/** The performance: `start` is where Play is pressed. A dense master: see MUSIC in Promo.tsx. */
const MUSIC = { src: 'source/performance.mp4', start: 110, alone: 0.17, hit: 0.24, underVoice: 0.045, result: 0.34 };
/** The bed of the published ad, before Play and after Stop. */
const BED = { src: 'source/background.wav', alone: 1, underVoice: 0.45, afterStop: 3.7 };
/** Pictures of the plugin window: 15 a second, and the host plays from this one on (readyFrames in DawCamSnapshot.cpp). */
const PLAY_FRAME = 60;
const LAST_FRAME = 299;
/** The host's screen capture: seconds shown, and the part of it on screen. */
const HOST = { src: 'source/daw.mp4', from: 0.2, to: 5.4, crop: [0, 30, 928, 640] as const };
const DUCK_ATTACK = 0.15;
const DUCK_RELEASE = 0.45;

const C = { night: '#06080c', panel: '#10151e', cyan: '#7be7f7', red: '#ff3b4f', silver: '#E6EAF2', dim: '#8C94A6' };
const FONT = 'Inter, "Segoe UI", system-ui, sans-serif';
const clamp = { extrapolateLeft: 'clamp', extrapolateRight: 'clamp' } as const;
const ease = (t: number) => (t < 0.5 ? 2 * t * t : 1 - (-2 * t + 2) ** 2 / 2);
const shot = (name: string) => staticFile(`shots/${name}.png`);

const waiting = delayRender('fonts');
Promise.all(
  [['Regular', '400 500'], ['SemiBold', '600'], ['Bold', '700 800']].map(async ([name, weight]) => {
    document.fonts.add(await new FontFace('Inter', `url(${staticFile(`fonts/Inter-${name}.ttf`)})`, { weight }).load());
  }),
).then(() => continueRender(waiting));

/** Play and Stop, in frames of their scenes. */
const playAt = (s: Scene8, fps: number) => Math.round((VOICE_DELAY + 0.75) * fps);
const stopAt = (s: Scene8, fps: number) => Math.round((VOICE_DELAY + 0.35) * fps);

export const Promo8 = ({ scenes }: Promo8Props) => {
  const { fps, durationInFrames } = useVideoConfig();
  const windows = scenes.filter((s) => s.voiceSeconds > 0).map((s) => [s.from / fps + VOICE_DELAY, s.from / fps + VOICE_DELAY + s.voiceSeconds] as const);
  const speaking = (f: number) => {
    const t = f / fps;
    return Math.max(0, ...windows.map(([a, b]) => Math.min(1, Math.max(0, Math.min((t - (a - DUCK_ATTACK)) / DUCK_ATTACK, (b + DUCK_RELEASE - t) / DUCK_RELEASE)))));
  };
  const level = (alone: number, under: number, f: number) => alone + (under - alone) * speaking(f);
  const of = (o: Overlay) => scenes.find((s) => s.overlay === o);
  const [rec, saved, render] = [of('rec'), of('saved'), of('render')];
  if (!rec || !saved || !render) return null;
  const play = rec.from + playAt(rec, fps);
  const stop = saved.from + stopAt(saved, fps);
  const result = render.from + resultAt(render, fps);
  return (
    <AbsoluteFill style={{ background: '#000' }}>
      {scenes.map((s) => (
        <Sequence key={s.id} from={s.from} durationInFrames={s.frames}>
          <AbsoluteFill style={{ background: `radial-gradient(circle at 50% 35%, #151b27 0%, ${C.night} 75%)` }} />
          <Picture scene={s} play={play - s.from} />
          {s.overlay !== 'end' && s.overlay !== 'title' ? <Caption cues={s.cues} /> : null}
          {s.voiceSeconds > 0 ? (
            <Sequence from={Math.round(VOICE_DELAY * fps)}>
              <Audio src={staticFile(`voice/${config.voice}/${s.id}.wav`)} />
            </Sequence>
          ) : null}
        </Sequence>
      ))}
      <Sequence durationInFrames={play}>
        <Audio src={staticFile(BED.src)} volume={(f) => level(BED.alone, BED.underVoice, f) * interpolate(f, [play - 9, play], [1, 0], clamp)} />
      </Sequence>
      {/* From Play to Stop, the sound of what the window shows. */}
      <Sequence from={play} durationInFrames={stop - play + 8}>
        <Audio
          src={staticFile(MUSIC.src)}
          startFrom={MUSIC.start * fps}
          volume={(f) => level(interpolate(f, [0.8 * fps, 2.5 * fps], [MUSIC.hit, MUSIC.alone], clamp), MUSIC.underVoice, play + f) * interpolate(f, [stop - play, stop - play + 8], [1, 0], clamp)}
        />
      </Sequence>
      <Sequence from={stop} durationInFrames={result - stop}>
        <Audio src={staticFile(BED.src)} startFrom={Math.round(BED.afterStop * fps)} volume={(f) => level(BED.alone, BED.underVoice, stop + f) * interpolate(f, [0, 9, result - stop - 9, result - stop], [0, 1, 1, 0], clamp)} />
      </Sequence>
      {/* From here on, the sound of the rendered file itself, also behind the end card. */}
      <Sequence from={result}>
        <Audio src={staticFile('shots/rendered.mp4')} volume={(f) => level(MUSIC.result, MUSIC.underVoice, result + f) * interpolate(result + f, [durationInFrames - 1.5 * fps, durationInFrames - 2], [1, 0], clamp)} />
      </Sequence>
    </AbsoluteFill>
  );
};

const resultAt = (s: Scene8, fps: number) => Math.round((VOICE_DELAY + s.voiceSeconds + RESULT_AFTER) * fps);

/** A part of the window: x, y and width, from 0 to 1. The height follows. */
type Box = [number, number, number];
const FULL: Box = [0, 0, 1];
/** Places in the editor window, from 0 to 1: x, y, width, height. */
const CARD = { title: [0.718, 0.071, 0.273, 0.152], picture: [0.718, 0.233, 0.273, 0.152], fade: [0.718, 0.511, 0.273, 0.105], sound: [0.718, 0.624, 0.273, 0.18] } as const;

/** `play` is the frame of Play, counted from the start of this scene. */
const Picture = ({ scene, play }: { scene: Scene8; play: number }) => {
  const frame = useCurrentFrame();
  const { fps } = useVideoConfig();
  /** The frame at a second of the voice. */
  const at = (seconds: number) => Math.round((VOICE_DELAY + seconds) * fps);
  const plugin = shot(`record-${String(Math.max(0, Math.min(LAST_FRAME, PLAY_FRAME + Math.floor((frame - play) / 2)))).padStart(4, '0')}`);
  const pluginRatio = 1200 / 936;
  switch (scene.overlay) {
    case 'title':
      return <Title frames={scene.frames} />;
    case 'insert': {
      const opens = Math.round((HOST.to - HOST.from) * fps);
      return (
        <>
          <Host opens={opens} />
          {frame >= opens ? (
            <Sequence from={opens} layout="none">
              <Window src={plugin} ratio={pluginRatio} from={FULL} to={FULL} frames={1} enter />
            </Sequence>
          ) : null}
        </>
      );
    }
    case 'rec':
      return (
        <>
          <Window src={plugin} ratio={pluginRatio} from={FULL} to={FULL} frames={1} />
          <Transport click={play} playing={frame >= play} button="play" />
        </>
      );
    case 'perform':
      return <Window src={plugin} ratio={pluginRatio} from={FULL} to={[0.08, 0.1, 0.8]} frames={scene.frames} />;
    case 'quality':
      return (
        <>
          <Window src={shot('settings')} ratio={pluginRatio} from={FULL} to={[0.08, 0.1, 0.82]} frames={scene.frames} enter />
          <Chip text="Up to 3840 x 2160" from={at(0.2)} top={330} />
          <Chip text="Lossless ALAC" from={at(1.7)} top={440} />
        </>
      );
    case 'saved': {
      const stop = stopAt(scene, fps);
      return (
        <>
          <Window src={frame < stop + 14 ? plugin : shot(`record-${String(PLAY_FRAME - 1).padStart(4, '0')}`)} ratio={pluginRatio} from={FULL} to={FULL} frames={1} />
          <Transport click={stop} playing={frame < stop} button="stop" />
          <FileCard from={stop + 20} />
        </>
      );
    }
    case 'takes': {
      const second = scene.cues[1]?.start ?? 2.2;
      const [open, renamed, click] = [at(second - 0.05), at(second + 0.95), at(second + 1.75)];
      return (
        <>
          <Window src={shot(frame < renamed ? 'takes-0' : frame < click + 5 ? 'takes-1' : 'takes-2')} from={FULL} to={FULL} frames={1} enter dim={frame >= open && frame < renamed}>
            <Pointer x={0.19} y={0.915} from={click - 18} click={click} until={click + 14} />
          </Window>
          <Dialog src="dialog-rename" from={open} to={renamed} />
        </>
      );
    }
    case 'edit': {
      const [title, picture, fade] = [at(0.25), at(0.85), at(1.55)];
      return (
        <Window src={shot(frame < title ? 'edit-0' : frame < picture ? 'edit-1' : 'edit-2')} from={FULL} to={FULL} frames={1}>
          <Ring box={CARD.title} from={title} to={picture} />
          <Ring box={CARD.picture} from={picture} to={fade} />
          <Ring box={CARD.fade} from={fade} />
        </Window>
      );
    }
    case 'swap': {
      const [drop, found] = [at(0.5), at(2.1)];
      return (
        <Window src={shot(frame < drop ? 'edit-2' : frame < found ? 'swap-0' : 'swap-1')} from={FULL} to={[0, 0.28, 0.72]} start={found - 12} frames={22}>
          <Ring box={CARD.sound} from={at(0.1)} to={found - 10} />
        </Window>
      );
    }
    case 'render': {
      const click = at(0.3);
      const result = resultAt(scene, fps);
      const step = Math.floor((frame - click - 3) / 4);
      if (frame >= result)
        return (
          <Sequence from={result}>
            <OffthreadVideo src={staticFile('shots/rendered.mp4')} muted style={{ width: '100%', height: '100%' }} />
          </Sequence>
        );
      return (
        <Window src={shot(step < 0 ? 'swap-1' : step <= 10 ? `render-${String(step).padStart(2, '0')}` : 'render-done')} from={[0, 0.28, 0.72]} to={[0, 0.28, 0.72]} frames={1}>
          <Pointer x={0.65} y={0.94} from={0} click={click} until={click + 16} />
        </Window>
      );
    }
    case 'end':
      return <EndCard frames={scene.frames} />;
  }
};

interface WindowProps {
  src: string;
  /** Width by height of the picture. */
  ratio?: number;
  from: Box;
  to: Box;
  /** The zoom starts here and takes `frames`. */
  start?: number;
  frames: number;
  enter?: boolean;
  dim?: boolean;
  /** Placed over the window in its own coordinates, and zoomed with it. */
  children?: React.ReactNode;
}
const Window = ({ src, ratio = 1280 / 790, from, to, start = 0, frames, enter, dim, children }: WindowProps) => {
  const frame = useCurrentFrame();
  const h = 880;
  const w = Math.round(h * ratio);
  const p = ease(interpolate(frame, [start, start + Math.max(1, frames)], [0, 1], clamp));
  const [x, y, size] = from.map((a, i) => a + (to[i] - a) * p);
  const k = enter ? ease(interpolate(frame, [0, 12], [0, 1], clamp)) : 1;
  return (
    <AbsoluteFill style={{ alignItems: 'center', paddingTop: 36 }}>
      <div style={{ width: w, height: h, position: 'relative', overflow: 'hidden', borderRadius: 12, opacity: k, transform: `scale(${0.97 + 0.03 * k})`, boxShadow: '0 30px 90px rgba(0,0,0,.8), 0 0 0 1px rgba(230,234,242,.14)' }}>
        <div style={{ position: 'absolute', width: w / size, height: h / size, left: (-Math.min(x, 1 - size) * w) / size, top: (-Math.min(y, 1 - size) * h) / size }}>
          <Img src={src} style={{ width: '100%', height: '100%', filter: dim ? 'brightness(.45)' : undefined }} />
          {children}
        </div>
      </div>
    </AbsoluteFill>
  );
};

const Dialog = ({ src, from, to }: { src: string; from: number; to: number }) => {
  const frame = useCurrentFrame();
  if (frame < from || frame >= to) return null;
  const a = ease(interpolate(frame, [from, from + 6], [0, 1], clamp));
  return (
    <AbsoluteFill style={{ alignItems: 'center', justifyContent: 'center', paddingBottom: 140 }}>
      <Img src={shot(src)} style={{ width: 760, borderRadius: 14, opacity: a, transform: `scale(${0.95 + 0.05 * a})`, boxShadow: '0 30px 90px rgba(0,0,0,.9)' }} />
    </AbsoluteFill>
  );
};

/** A frame around a part of the window. */
const Ring = ({ box: [x, y, w, h], from, to = 1e6 }: { box: readonly [number, number, number, number]; from: number; to?: number }) => {
  const frame = useCurrentFrame();
  if (frame < from || frame >= to) return null;
  const a = ease(interpolate(frame, [from, from + 7], [0, 1], clamp));
  return (
    <div style={{ position: 'absolute', left: `${x * 100}%`, top: `${y * 100}%`, width: `${w * 100}%`, height: `${h * 100}%`, borderRadius: 12, border: `4px solid ${C.red}`, boxShadow: `0 0 30px ${C.red}88`, opacity: a, transform: `scale(${1.08 - 0.08 * a})` }} />
  );
};

const Pointer = ({ x, y, from, click, until }: { x: number; y: number; from: number; click: number; until: number }) => {
  const frame = useCurrentFrame();
  if (frame < from || frame >= until) return null;
  const m = ease(interpolate(frame, [from, click - 3], [0, 1], clamp));
  const ring = interpolate(frame, [click, click + 8], [0, 1], clamp);
  return (
    <div style={{ position: 'absolute', left: `${(x + (1 - m) * 0.14) * 100}%`, top: `${(y - (1 - m) * 0.2) * 100}%` }}>
      {frame >= click ? <div style={{ position: 'absolute', left: -40 * ring, top: -40 * ring, width: 80 * ring, height: 80 * ring, borderRadius: 99, border: `4px solid ${C.cyan}`, opacity: 1 - ring * 0.6 }} /> : null}
      <svg width="44" height="64" viewBox="0 0 17 25" style={{ position: 'absolute' }}>
        <path d="M1 1v19l4.6-4.4 3 7 3-1.3-3-6.8h6.4z" fill="#fff" stroke="#000" strokeWidth="1.3" />
      </svg>
    </div>
  );
};

/** DAWCam dropped on the master, in the host. The capture's own title bar is outside the crop. It stops where the window opens. */
const Host = ({ opens }: { opens: number }) => {
  const frame = useCurrentFrame();
  const { fps } = useVideoConfig();
  const [x, y, w, h] = HOST.crop;
  const z = 880 / h;
  const back = ease(interpolate(frame, [opens, opens + 12], [0, 1], clamp));
  return (
    <AbsoluteFill style={{ alignItems: 'center', paddingTop: 36, filter: `brightness(${1 - back * 0.65}) blur(${back * 8}px)` }}>
      <div style={{ width: w * z, height: 880, position: 'relative', overflow: 'hidden', borderRadius: 12 }}>
        <Freeze frame={opens - 1} active={frame >= opens}>
          <OffthreadVideo src={staticFile(HOST.src)} startFrom={Math.round(HOST.from * fps)} muted style={{ position: 'absolute', left: -x * z, top: -y * z, width: 1920 * z, height: 1080 * z, maxWidth: 'none' }} />
        </Freeze>
      </div>
    </AbsoluteFill>
  );
};

/** The host's Play and Stop, drawn for the video: no host in particular. */
const Transport = ({ click, playing, button }: { click: number; playing: boolean; button: 'play' | 'stop' }) => {
  const frame = useCurrentFrame();
  const ring = interpolate(frame, [click, click + 9], [0, 1], clamp);
  const press = frame >= click && frame < click + 5 ? 0.92 : 1;
  const key = (name: 'play' | 'stop', lit: boolean) => (
    <div style={{ width: 116, height: 116, borderRadius: 18, background: C.panel, border: `2px solid ${lit ? C.cyan : 'rgba(230,234,242,.2)'}`, display: 'flex', alignItems: 'center', justifyContent: 'center', position: 'relative', transform: `scale(${name === button ? press : 1})` }}>
      <svg width="54" height="54" viewBox="0 0 24 24" fill={lit ? C.cyan : C.dim}>{name === 'play' ? <path d="M5 2l16 10L5 22z" /> : <rect x="4" y="4" width="16" height="16" rx="2" />}</svg>
      {name === button && frame >= click && ring < 1 ? <div style={{ position: 'absolute', inset: -40 * ring, borderRadius: 40, border: `4px solid ${C.cyan}`, opacity: 1 - ring }} /> : null}
    </div>
  );
  return (
    <div style={{ position: 'absolute', left: 60, top: 400, fontFamily: FONT }}>
      <div style={{ display: 'flex', gap: 20 }}>
        {key('play', playing)}
        {key('stop', !playing)}
      </div>
      <div style={{ color: C.dim, fontSize: 28, fontWeight: 600, marginTop: 18, textAlign: 'center' }}>Your DAW</div>
    </div>
  );
};

const Chip = ({ text, from, top }: { text: string; from: number; top: number }) => {
  const a = ease(interpolate(useCurrentFrame(), [from, from + 10], [0, 1], clamp));
  return <div style={{ position: 'absolute', left: 40, top, padding: '16px 26px', borderRadius: 14, background: C.panel, border: '1px solid rgba(230,234,242,.25)', color: '#fff', fontFamily: FONT, fontSize: 34, fontWeight: 700, opacity: a, transform: `translateX(${(a - 1) * 24}px)` }}>{text}</div>;
};

/** The one file that a take is. */
const FileCard = ({ from }: { from: number }) => {
  const a = ease(interpolate(useCurrentFrame(), [from, from + 12], [0, 1], clamp));
  return (
    <AbsoluteFill style={{ alignItems: 'center', paddingTop: 330 }}>
      <div style={{ display: 'flex', alignItems: 'center', gap: 28, padding: '30px 44px', borderRadius: 20, background: 'rgba(16,21,30,.96)', border: '1px solid rgba(230,234,242,.25)', color: '#fff', fontFamily: FONT, opacity: a, transform: `scale(${0.92 + 0.08 * a})`, boxShadow: '0 24px 80px rgba(0,0,0,.8)' }}>
        <div style={{ width: 96, height: 114, borderRadius: 12, background: C.red, display: 'flex', alignItems: 'flex-end', justifyContent: 'center', paddingBottom: 14, fontSize: 28, fontWeight: 800, boxSizing: 'border-box' }}>MP4</div>
        <div>
          <div style={{ fontSize: 36, fontWeight: 700 }}>Dark Cyber Jam_20261212_214500.mp4</div>
          <div style={{ fontSize: 28, opacity: 0.8, marginTop: 8 }}>Video and audio, in sync</div>
        </div>
      </div>
    </AbsoluteFill>
  );
};

const Title = ({ frames }: { frames: number }) => {
  const frame = useCurrentFrame();
  const a = ease(interpolate(frame, [3, 18], [0, 1], clamp)) * interpolate(frame, [frames - 10, frames], [1, 0], clamp);
  return (
    <AbsoluteFill style={{ alignItems: 'center', justifyContent: 'center', textAlign: 'center', fontFamily: FONT, color: '#fff', opacity: a }}>
      <Img src={staticFile('logo.jpg')} style={{ height: 480, borderRadius: 18 }} />
      <div style={{ fontSize: 50, fontWeight: 600, marginTop: 44 }}>A DAW plugin that records your jams, video in sync</div>
    </AbsoluteFill>
  );
};

/** One sentence at a time, timed from ElevenLabs' alignment (captions.json). */
const Caption = ({ cues }: { cues: Cue[] }) => {
  const frame = useCurrentFrame();
  const { fps } = useVideoConfig();
  const t = frame / fps - VOICE_DELAY;
  const i = cues.findIndex((c, k) => t >= c.start - 0.05 && t < (k + 1 < cues.length ? cues[k + 1].start - 0.05 : c.end + 0.4));
  if (i < 0) return null;
  const a = interpolate((t - cues[i].start + 0.05) * fps, [0, 5], [0, 1], clamp);
  return (
    <AbsoluteFill style={{ justifyContent: 'flex-end', alignItems: 'center', paddingBottom: 40 }}>
      <div style={{ fontFamily: FONT, fontSize: 44, fontWeight: 600, color: '#fff', background: 'rgba(8,10,14,.86)', padding: '14px 30px', borderRadius: 16, maxWidth: 1700, textAlign: 'center', textWrap: 'balance', opacity: a, transform: `translateY(${(1 - a) * 12}px)` }}>
        {cues[i].text}
      </div>
    </AbsoluteFill>
  );
};

const EndCard = ({ frames }: { frames: number }) => {
  const frame = useCurrentFrame();
  const rise = interpolate(frame, [0, 14], [0, 1], clamp);
  const url = interpolate(frame, [16, 30], [0, 1], clamp);
  const fadeOut = interpolate(frame, [frames - 15, frames], [1, 0], clamp);
  return (
    <AbsoluteFill style={{ background: 'radial-gradient(circle at 50% 40%, #2a1418 0%, #0a0a0a 72%)', alignItems: 'center', justifyContent: 'center', textAlign: 'center', fontFamily: FONT, color: '#fff', opacity: fadeOut * rise }}>
      <Img src={staticFile('logo.jpg')} style={{ height: 440, borderRadius: 18, transform: `scale(${0.94 + 0.06 * rise})` }} />
      <div style={{ fontSize: 44, fontWeight: 600, marginTop: 30 }}>Your webcam and your mix, recorded together</div>
      <div style={{ marginTop: 26, opacity: url, transform: `translateY(${(1 - url) * 12}px)` }}>
        <div style={{ fontSize: 60, fontWeight: 800, color: C.red }}>{config.url}</div>
        <div style={{ fontSize: 30, marginTop: 12, opacity: 0.8 }}>Version 0.8.0. Free and open source. Records video on Windows only.</div>
      </div>
      <div style={{ position: 'absolute', bottom: 26, fontSize: 19, opacity: 0.5 }}>Music and performance: Dark Cyber Jam by AlienMind</div>
    </AbsoluteFill>
  );
};
