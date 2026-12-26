// The pictures of the 0.8.0 promo: cuts takes out of the performance, then lets DawCamSnapshot
// draw the real windows working on them. Opens no camera and no window.
//
//   1. In the repo root: cmake --build build --config Release --target DawCamSnapshot
//   2. In video/:        node scripts/shots.mjs
//
// From tmp/promo/source/performance.mp4 and tmp/promo/logo.jpg to tmp/promo8/shots/.

import { execFileSync, spawn } from 'node:child_process';
import { copyFileSync, mkdirSync, rmSync, utimesSync } from 'node:fs';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const video = resolve(dirname(fileURLToPath(import.meta.url)), '..');
const root = resolve(video, '..');
const source = join(root, 'tmp/promo/source/performance.mp4');
const out = join(root, 'tmp/promo8');
const material = join(out, 'material');
const shots = join(out, 'shots');
const cli = join(video, 'node_modules/@remotion/cli/remotion-cli.js');
const ffmpeg = (...args) => execFileSync(process.execPath, [cli, 'ffmpeg', '-y', '-loglevel', 'error', ...args.map(String)], { cwd: video, stdio: 'inherit' });

for (const dir of [material, shots]) rmSync(dir, { recursive: true, force: true });
for (const dir of ['takes', 'frames']) mkdirSync(join(material, dir), { recursive: true });
mkdirSync(shots, { recursive: true });

// Name, where it starts in the performance, seconds, when it was saved.
const takes = [
  ['Dark Cyber Jam_20261212_214500', 110, 40, '2026-12-12T21:45:40'],
  ['Slow blues in A_20261214_190210', 30, 74, '2026-12-14T19:03:24'],
  ['Untitled_20261215_201133', 200, 52, '2026-12-15T20:12:25'],
  ['Untitled_20261215_203847', 260, 9, '2026-12-15T20:38:56'],
  ['Kitchen riff_20261218_183015', 150, 31, '2026-12-18T18:30:46'],
];
for (const [name, start, seconds, saved] of takes) {
  const file = join(material, 'takes', `${name}.mp4`);
  ffmpeg('-ss', start, '-i', source, '-t', seconds, '-c', 'copy', file);
  utimesSync(file, new Date(saved), new Date(saved));
}
const wav = join(material, 'takes', 'Slow blues in A_20261214_190210.wav');
ffmpeg('-ss', 30, '-i', source, '-t', 74, '-vn', wav);
// The same music, longer and at another level, as a mix made later would be.
ffmpeg('-ss', 98, '-i', source, '-t', 70, '-vn', '-af', 'volume=1.4', join(material, 'Dark Cyber Jam (new mix).wav'));
ffmpeg('-ss', 114, '-i', source, '-t', 5.4, '-r', 15, '-q:v', 2, join(material, 'frames', '%04d.jpg'));
ffmpeg('-i', join(root, 'tmp/promo/logo.jpg'), '-vf', 'crop=iw*0.26:ih*0.34:iw*0.37:ih*0.195,scale=700:-1', '-frames:v', 1, join(material, 'picture.png'));

const draw = (part) => new Promise((done, fail) => spawn(join(root, 'build/DawCamSnapshot_artefacts/Release/DawCamSnapshot.exe'), [shots, '--video', part, material], { stdio: 'inherit' })
  .on('exit', (code) => (code === 0 ? done() : fail(new Error(`${part}: exit code ${code}`)))));
await Promise.all([draw('plugin'), draw('editor')]);
copyFileSync(join(material, 'takes', 'Dark Cyber Jam_20261212_214500_edit.mp4'), join(shots, 'rendered.mp4'));
