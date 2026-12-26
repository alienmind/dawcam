import { AbsoluteFill, Composition, OffthreadVideo, staticFile } from 'remotion';
import config from '../video.config.json';
import script from '../script.json';
import { Promo, type Cue, type PromoProps, type SceneData } from './Promo';
import script8 from '../script-0.8.0.json';
import { Promo8, RESULT_SECONDS, VOICE_DELAY as DELAY8, type Promo8Props, type Scene8 } from './Promo8';

const AIR = 0.7; // seconds of picture after each line
const VOICE_DELAY = 0.3; // seconds of picture before a line, unless the scene sets voiceDelay
const CLOSE_AIR = 2.6; // the end card stays this long after its line

async function json<T>(path: string): Promise<T> {
  const res = await fetch(staticFile(path));
  if (!res.ok) throw new Error(`Missing asset ${path}: run the voice step first (pnpm voice)`);
  return (await res.json()) as T;
}

/** 24 frames of the performance, one every 14 s, to pick `performanceStart` from. */
const Contact = () => (
  <AbsoluteFill style={{ backgroundColor: '#000', display: 'flex', flexWrap: 'wrap' }}>
    {Array.from({ length: 24 }, (_, i) => (
      <div key={i} style={{ width: 320, height: 180, position: 'relative' }}>
        <OffthreadVideo src={staticFile(config.performance)} startFrom={i * 14 * config.fps} muted style={{ width: 320, height: 180 }} />
        <div style={{ position: 'absolute', left: 6, top: 4, color: '#ff0', font: '700 20px monospace', textShadow: '0 0 4px #000' }}>{i * 14}s</div>
      </div>
    ))}
  </AbsoluteFill>
);

/** Scene timing from the voice: the same for every size of the ad. */
const promoMetadata = async () => {
  const voice = await json<Record<string, number>>(`voice/${config.voice}/durations.json`);
  const captions = await json<Record<string, Cue[]>>(`voice/${config.voice}/captions.json`);
  let from = 0;
  const last = script.scenes.length - 1;
  const scenes: SceneData[] = script.scenes.map((s, i) => {
    const voiceSeconds = voice[s.id] ?? 0;
    const pause = ('break' in s ? s.break : null) as SceneData['pause'];
    const voiceDelay = 'voiceDelay' in s ? (s.voiceDelay as number) : VOICE_DELAY;
    const seconds = Math.max('seconds' in s ? (s.seconds as number) : 0, voiceDelay + voiceSeconds + (pause?.seconds ?? 0) + (i === last ? CLOSE_AIR : AIR));
    const frames = Math.round(seconds * config.fps);
    const scene: SceneData = {
      id: s.id,
      text: s.voice,
      cues: captions[s.id] ?? [],
      from,
      frames,
      voiceSeconds,
      voiceDelay,
      pause,
      overlay: s.overlay as SceneData['overlay'],
      zoom: ('zoom' in s ? s.zoom : null) as SceneData['zoom'],
    };
    from += frames;
    return scene;
  });
  return { durationInFrames: from, props: { scenes, performanceStart: script.performanceStart } };
};

/** The promo of 0.8.0: the voice, a little air, and the rendered file after its line. */
const metadata8 = async () => {
  const voice = await json<Record<string, number>>(`voice/${config.voice}/durations.json`);
  const captions = await json<Record<string, Cue[]>>(`voice/${config.voice}/captions.json`);
  let from = 0;
  const scenes = script8.scenes.map((s): Scene8 => {
    const air = s.overlay === 'end' ? CLOSE_AIR : s.overlay === 'render' ? 0.55 + RESULT_SECONDS : 0.5;
    const least = 'seconds' in s ? (s.seconds as number) : s.overlay === 'insert' ? 6.6 : 0;
    const frames = Math.round(Math.max(least, DELAY8 + voice[s.id] + air) * config.fps);
    from += frames;
    return { id: s.id, cues: captions[s.id] ?? [], from: from - frames, frames, voiceSeconds: voice[s.id], overlay: s.overlay as Scene8['overlay'] };
  });
  return { durationInFrames: from, props: { scenes } };
};

const defaultProps = { scenes: [], performanceStart: script.performanceStart } satisfies PromoProps;

export const Root = () => (
  <>
    <Composition
      id="Promo"
      component={Promo}
      fps={config.fps}
      width={config.width}
      height={config.height}
      durationInFrames={config.fps * 40}
      defaultProps={defaultProps}
      calculateMetadata={promoMetadata}
    />
    {/* The 9:16 cut for Instagram Reels and Stories, and YouTube Shorts: the same scenes, voice and captions. */}
    <Composition
      id="PromoVertical"
      component={Promo}
      fps={config.fps}
      width={1080}
      height={1920}
      durationInFrames={config.fps * 40}
      defaultProps={defaultProps}
      calculateMetadata={promoMetadata}
    />
    {/* About 0.8.0, with tmp/promo8 as the public folder. */}
    <Composition id="Promo8" component={Promo8} fps={config.fps} width={config.width} height={config.height} durationInFrames={config.fps * 45} defaultProps={{ scenes: [] } satisfies Promo8Props} calculateMetadata={metadata8} />
    <Composition id="Contact" component={Contact} fps={config.fps} width={1920} height={720} durationInFrames={1} />
  </>
);
