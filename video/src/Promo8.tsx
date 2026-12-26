// The promo of 0.8.0 (video/script-0.8.0.json), with tmp/promo8 as the public folder. The windows are the real
// ones, drawn by DawCamSnapshot while it renames, extracts, lines up and renders real takes (scripts/shots.mjs).
// The clip after "Render" is the file that the render made.
import { AbsoluteFill, Audio, Img, OffthreadVideo, Sequence, continueRender, delayRender, interpolate, staticFile, useCurrentFrame, useVideoConfig } from 'remotion';
import config from '../video.config.json';
import type { Cue } from './Promo';

type Overlay = 'hook' | 'record' | 'list' | 'rename' | 'extract' | 'title' | 'swap' | 'render' | 'end';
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

/** The performance, from the same place as the take in the pictures. A dense master: see MUSIC in Promo.tsx. */
const MUSIC = { src: 'source/performance.mp4', start: 112, alone: 0.17, underVoice: 0.045, result: 0.34 };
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

export const Promo8 = ({ scenes }: Promo8Props) => {
  const { fps, durationInFrames } = useVideoConfig();
  const windows = scenes.map((s) => [s.from / fps + VOICE_DELAY, s.from / fps + VOICE_DELAY + s.voiceSeconds] as const);
  const speaking = (t: number) =>
    Math.max(0, ...windows.map(([a, b]) => Math.min(1, Math.max(0, Math.min((t - (a - DUCK_ATTACK)) / DUCK_ATTACK, (b + DUCK_RELEASE - t) / DUCK_RELEASE)))));
  const render = scenes.find((s) => s.overlay === 'render');
  const resultFrom = render ? render.from + resultAt(render, fps) : durationInFrames;
  return (
    <AbsoluteFill style={{ background: '#000' }}>
      {scenes.map((s) => (
        <Sequence key={s.id} from={s.from} durationInFrames={s.frames}>
          <AbsoluteFill style={{ background: `radial-gradient(circle at 50% 35%, #151b27 0%, ${C.night} 75%)` }} />
          <Picture scene={s} />
          {s.overlay !== 'end' ? <Caption cues={s.cues} /> : null}
          <Sequence from={Math.round(VOICE_DELAY * fps)}>
            <Audio src={staticFile(`voice/${config.voice}/${s.id}.wav`)} />
          </Sequence>
        </Sequence>
      ))}
      <Sequence durationInFrames={Math.max(1, resultFrom)}>
        <Audio
          src={staticFile(MUSIC.src)}
          startFrom={MUSIC.start * fps}
          volume={(f) => (MUSIC.alone + (MUSIC.underVoice - MUSIC.alone) * speaking(f / fps)) * interpolate(f, [resultFrom - 12, resultFrom], [1, 0], clamp)}
        />
      </Sequence>
      {/* From here on, the sound of the rendered file itself, also behind the end card. */}
      <Sequence from={resultFrom}>
        <Audio
          src={staticFile('shots/rendered.mp4')}
          volume={(f) => (MUSIC.result + (MUSIC.underVoice - MUSIC.result) * speaking((resultFrom + f) / fps)) * interpolate(resultFrom + f, [durationInFrames - 1.5 * fps, durationInFrames - 2], [1, 0], clamp)}
        />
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

const Picture = ({ scene }: { scene: Scene8 }) => {
  const frame = useCurrentFrame();
  const { fps } = useVideoConfig();
  /** The frame at a second of the voice. */
  const at = (seconds: number) => Math.round((VOICE_DELAY + seconds) * fps);
  switch (scene.overlay) {
    case 'hook':
      return <Hook second={at(scene.cues[1]?.start ?? 1.6) - 4} />;
    case 'record':
      return <Window src={shot(`record-${String(Math.min(80, Math.floor(frame / 2))).padStart(4, '0')}`)} ratio={1200 / 936} from={FULL} to={FULL} frames={1} enter />;
    case 'list':
      return <Window src={shot('takes-0')} from={FULL} to={[0, 0, 0.89]} frames={scene.frames} enter />;
    case 'rename': {
      const [a, b, c, d] = [at(0.1), at(1.05), at(1.3), at(2.45)];
      const src = frame < b ? 'takes-0' : frame < c ? 'takes-1' : frame < d ? 'takes-2' : 'takes-3';
      return (
        <>
          <Window src={shot(src)} from={[0, 0, 0.89]} to={[0, 0, 0.89]} frames={1} dim={(frame >= a && frame < b) || (frame >= c && frame < d)} />
          <Dialog src="dialog-rename" from={a} to={b} />
          <Dialog src="dialog-trash" from={c} to={d} />
        </>
      );
    }
    case 'extract': {
      const click = at(scene.cues[1]?.start ?? 1.7) + 6;
      return (
        <Window src={shot(frame < click + 5 ? 'takes-3' : 'takes-4')} from={FULL} to={[0.42, 0, 0.58]} start={click + 8} frames={20}>
          <Pointer x={0.19} y={0.915} from={click - 24} click={click} until={click + 14} />
          <Ring box={[0.905, 0.203, 0.05, 0.05]} from={click + 24} />
        </Window>
      );
    }
    case 'title': {
      const [title, picture, fade] = [at(0.25), at(1.05), at(1.75)];
      return (
        <Window src={shot(frame < title ? 'edit-0' : frame < picture ? 'edit-1' : 'edit-2')} from={FULL} to={FULL} frames={1}>
          <Ring box={CARD.title} from={title} to={picture} />
          <Ring box={CARD.picture} from={picture} to={fade} />
          <Ring box={CARD.fade} from={fade} />
        </Window>
      );
    }
    case 'swap': {
      const [drop, found] = [at(scene.cues[1]?.start ?? 1.4) + 4, at(3.2)];
      return (
        <Window src={shot(frame < drop ? 'edit-2' : frame < found ? 'swap-0' : 'swap-1')} from={FULL} to={[0, 0.28, 0.72]} start={found - 12} frames={22}>
          <Ring box={CARD.sound} from={at(0.2)} to={found - 10} />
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

/** The performance, then what the folder of someone who records a lot looks like. */
const Hook = ({ second }: { second: number }) => {
  const frame = useCurrentFrame();
  const { fps } = useVideoConfig();
  const b = ease(interpolate(frame, [second, second + 10], [0, 1], clamp));
  const names = ['VID_0412.mp4', 'jam final.mp4', 'recording (7).mp4', 'jam final 2.mp4', 'untitled.mp4', 'VID_0413.mp4', 'new take.mp4', 'jam final REAL.mp4', 'untitled 2.mp4', 'recording (8).mp4', 'VID_0398.mp4', 'test test.mp4'];
  return (
    <AbsoluteFill>
      <OffthreadVideo src={staticFile(MUSIC.src)} startFrom={MUSIC.start * fps} muted style={{ width: '100%', height: '100%', filter: `blur(${b * 14}px) brightness(${1 - b * 0.65})` }} />
      <AbsoluteFill style={{ alignItems: 'center', justifyContent: 'center', paddingBottom: 130 }}>
        <div style={{ display: 'grid', gridTemplateColumns: 'repeat(3, 480px)', gap: 26, fontFamily: FONT }}>
          {names.map((name, i) => {
            const a = ease(interpolate(frame, [second + i * 1.6, second + i * 1.6 + 7], [0, 1], clamp));
            return (
              <div key={name} style={{ padding: '30px 32px', borderRadius: 14, background: 'rgba(16,21,30,.92)', border: '1px solid rgba(230,234,242,.18)', color: C.silver, fontSize: 32, fontWeight: 600, opacity: a, transform: `translateY(${(1 - a) * 26}px)` }}>
                {name}
              </div>
            );
          })}
        </div>
      </AbsoluteFill>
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
      <div style={{ fontSize: 44, fontWeight: 600, marginTop: 30 }}>Record it, find it, share it</div>
      <div style={{ marginTop: 26, opacity: url, transform: `translateY(${(1 - url) * 12}px)` }}>
        <div style={{ fontSize: 60, fontWeight: 800, color: C.red }}>{config.url}</div>
        <div style={{ fontSize: 30, marginTop: 12, opacity: 0.8 }}>Version 0.8.0. Free and open source. Records video on Windows only.</div>
      </div>
      <div style={{ position: 'absolute', bottom: 26, fontSize: 19, opacity: 0.5 }}>Music and performance: Dark Cyber Jam by AlienMind</div>
    </AbsoluteFill>
  );
};
