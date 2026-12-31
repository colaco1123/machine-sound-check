// Times fingerprint() on an 8 s, 48 kHz clip with the JavaScript and the
// WebAssembly paths, and reports how far apart their unrounded results are.
// Run from the repo root: node native/bench.mjs [runs]
import { isDeepStrictEqual } from 'node:util';
import { analyse, fingerprint, fakeFan, nativeReady } from '../engine.js';

if (!(await nativeReady)) { console.error('dsp.wasm did not load; build it with native/build-wasm.sh'); process.exit(1); }
const runs = +(process.argv[2] || 30), RATE = 48000;
const clip = fakeFan({ rate: RATE, seconds: 8, wear: 1, seed: 3 });

function time(engine) {
  for (let i = 0; i < 5; i++) fingerprint(clip, RATE, engine); // warm up the JIT
  const t = [];
  for (let i = 0; i < runs; i++) { const a = performance.now(); fingerprint(clip, RATE, engine); t.push(performance.now() - a); }
  t.sort((a, b) => a - b);
  return { median: t[t.length >> 1], min: t[0] };
}
const js = time('js'), wasm = time('wasm');
console.log(`node ${process.version}, ${runs} runs each, 8 s clip at 48 kHz (${clip.length} samples)`);
console.log(`JavaScript   median ${js.median.toFixed(2)} ms  (best ${js.min.toFixed(2)} ms)`);
console.log(`WebAssembly  median ${wasm.median.toFixed(2)} ms  (best ${wasm.min.toFixed(2)} ms)`);
console.log(`speed-up     ${(js.median / wasm.median).toFixed(2)}x on the median`);

// Largest unrounded differences over a spread of inputs.
const worst = { level: 0, bands: 0, mid: 0, toneHeight: 0, toneBinsDiffer: 0, spiky: 0, rateHz: 0, best: 0, depth: 0, clipped: 0 };
const rel = (a, b) => Math.abs(a - b) / Math.max(Math.abs(b), 1e-300);
let cases = 0, sameRounded = 0;
for (const rate of [48000, 44100, 24000]) for (const wear of [0, 0.25, 0.5, 1]) for (const seed of [1, 2, 3]) {
  const x = fakeFan({ rate, seconds: 8, wear, seed });
  const a = analyse(x, rate, 'js'), b = analyse(x, rate, 'wasm');
  cases++;
  if (isDeepStrictEqual(fingerprint(x, rate, 'js'), fingerprint(x, rate, 'wasm'))) sameRounded++;
  worst.level = Math.max(worst.level, Math.abs(a.level - b.level));
  worst.mid = Math.max(worst.mid, Math.abs(a.mid - b.mid));
  a.bands.forEach((v, i) => { worst.bands = Math.max(worst.bands, v === null ? (b.bands[i] === null ? 0 : Infinity) : Math.abs(v - b.bands[i])); });
  const bt = new Map(b.tones.map(([i, t]) => [i, t]));
  if (a.tones.length !== b.tones.length || a.tones.some(([i]) => !bt.has(i))) worst.toneBinsDiffer++;
  for (const [i, t] of a.tones) if (bt.has(i)) worst.toneHeight = Math.max(worst.toneHeight, Math.abs(t - bt.get(i)));
  worst.spiky = Math.max(worst.spiky, rel(b.spiky, a.spiky));
  worst.rateHz = Math.max(worst.rateHz, a.rateHz === null ? (b.rateHz === null ? 0 : Infinity) : Math.abs(a.rateHz - b.rateHz));
  worst.best = Math.max(worst.best, Math.abs(a.best - b.best));
  worst.depth = Math.max(worst.depth, rel(b.depth, a.depth));
  worst.clipped = Math.max(worst.clipped, Math.abs(a.clipped - b.clipped));
}
console.log(`\nlargest unrounded differences over ${cases} clips (rates 48000, 44100 and 24000, wear 0 to 1, 3 seeds):`);
console.log(`  level ${worst.level.toExponential(2)} dB, bands ${worst.bands.toExponential(2)} dB, mid ${worst.mid.toExponential(2)} dB`);
console.log(`  tone heights ${worst.toneHeight.toExponential(2)} dB, clips with a different set of tone bins: ${worst.toneBinsDiffer}`);
console.log(`  spiky ${worst.spiky.toExponential(2)} relative, repeat rate ${worst.rateHz.toExponential(2)} Hz, best ${worst.best.toExponential(2)}, depth ${worst.depth.toExponential(2)} relative, clipped count ${worst.clipped}`);
console.log(`  rounded fingerprints identical in ${sameRounded} of ${cases} clips`);
