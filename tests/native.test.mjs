// Checks the WebAssembly analysis (dsp.wasm, built from native/) against the
// JavaScript reference in engine.js.
//
// Tolerances, per field:
//   unrounded (analyse):  level, band levels, band median, tone heights within 1e-9 dB;
//                         same tone bins; clipped count exact; spiky, best and depth
//                         within 1e-12 relative; repeat rate within 1e-9 Hz.
//   fingerprint():        clipped and seconds exact; level, bands, tone heights, spiky and
//                         repeat within one rounding step (0.1); depth within 0.01;
//                         same tone frequencies.
import test from 'node:test';
import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import { fft, spectrum, analyse, fingerprint, fakeFan, nativeReady, useNative, usingNative } from '../engine.js';
import { loadDsp } from '../dsp.js';

const wasmBytes = await readFile(new URL('../dsp.wasm', import.meta.url));
const dsp = await loadDsp(wasmBytes);
assert.ok(dsp, 'dsp.wasm should load');
assert.equal(await nativeReady, true, 'engine.js should pick up dsp.wasm');

const near = (a, b, tol, what) => assert.ok(Math.abs(a - b) <= tol, `${what}: ${a} vs ${b} (tolerance ${tol})`);
const relNear = (a, b, tol, what) => near(a, b, tol * Math.max(Math.abs(b), 1e-300), what);
let seed = 7;
const rnd = () => { seed = (seed * 1664525 + 1013904223) % 4294967296; return seed / 2147483648 - 1; };

test('the WebAssembly FFT matches the JavaScript FFT', () => {
  for (let n = 4; n <= 4096; n *= 4) {
    const re = Float64Array.from({ length: n }, rnd), im = Float64Array.from({ length: n }, rnd);
    const re2 = re.slice(), im2 = im.slice();
    fft(re, im); dsp.fft(re2, im2);
    const peak = Math.max(...re.map(Math.abs), ...im.map(Math.abs));
    for (let k = 0; k < n; k++) { near(re2[k], re[k], 1e-12 * peak, `re[${k}] n=${n}`); near(im2[k], im[k], 1e-12 * peak, `im[${k}] n=${n}`); }
  }
});

test('the WebAssembly spectrum matches the JavaScript spectrum', () => {
  const x = Float32Array.from({ length: 48000 }, (_, i) => Math.sin(i * 0.13) * 0.4 + 0.1 * rnd());
  const a = spectrum(x), b = dsp.spectrum(x, 4096), peak = Math.max(...a);
  assert.equal(b.length, a.length);
  for (let k = 0; k < a.length; k++) near(b[k], a[k], 1e-12 * peak, `bin ${k}`);
  assert.ok(dsp.spectrum(new Float32Array(100), 4096).every((v) => v === 0), 'too short for one frame gives zeros');
});

const cases = [];
for (const rate of [48000, 44100, 24000]) for (const wear of [0, 0.3, 0.6, 1]) for (const s of [1, 5]) cases.push({ rate, wear, seed: s });

test('unrounded results agree on synthetic fans', () => {
  for (const c of cases) {
    const x = fakeFan({ rate: c.rate, seconds: 6, wear: c.wear, seed: c.seed }), tag = JSON.stringify(c);
    const a = analyse(x, c.rate, 'js'), b = analyse(x, c.rate, 'wasm');
    near(b.level, a.level, 1e-9, `${tag} level`);
    assert.equal(b.clipped, a.clipped, `${tag} clipped`);
    near(b.mid, a.mid, 1e-9, `${tag} mid`);
    assert.equal(b.bands.length, a.bands.length);
    a.bands.forEach((v, i) => (v === null ? assert.equal(b.bands[i], null, `${tag} band ${i}`) : near(b.bands[i], v, 1e-9, `${tag} band ${i}`)));
    assert.deepEqual(b.tones.map((t) => t[0]), a.tones.map((t) => t[0]), `${tag} tone bins`);
    a.tones.forEach(([, t], i) => near(b.tones[i][1], t, 1e-9, `${tag} tone ${i}`));
    relNear(b.spiky, a.spiky, 1e-12, `${tag} spiky`);
    relNear(b.best, a.best, 1e-12, `${tag} best`);
    relNear(b.depth, a.depth, 1e-12, `${tag} depth`);
    if (a.rateHz === null) assert.equal(b.rateHz, null, `${tag} rate`); else near(b.rateHz, a.rateHz, 1e-9, `${tag} rate`);
  }
});

test('fingerprints agree within the rounding of each field', () => {
  for (const c of cases) {
    const x = fakeFan({ rate: c.rate, seconds: 6, wear: c.wear, seed: c.seed }), tag = JSON.stringify(c);
    const a = fingerprint(x, c.rate, 'js'), b = fingerprint(x, c.rate, 'wasm');
    assert.equal(b.clipped, a.clipped); assert.equal(b.seconds, a.seconds);
    near(b.level, a.level, 0.1 + 1e-9, `${tag} level`);
    near(b.spiky, a.spiky, 0.1 + 1e-9, `${tag} spiky`);
    near(b.depth, a.depth, 0.01 + 1e-9, `${tag} depth`);
    if (a.repeat === null) assert.equal(b.repeat, null); else near(b.repeat, a.repeat, 0.1 + 1e-9, `${tag} repeat`);
    a.bands.forEach((v, i) => (v === null ? assert.equal(b.bands[i], null) : near(b.bands[i], v, 0.1 + 1e-9, `${tag} band ${i}`)));
    const heights = new Map(b.tones);
    assert.deepEqual([...heights.keys()].sort(), a.tones.map((t) => t[0]).sort(), `${tag} tone frequencies`);
    for (const [hz, tall] of a.tones) near(heights.get(hz), tall, 0.1 + 1e-9, `${tag} tone ${hz}`);
  }
});

test('any array type works on the WebAssembly path', () => {
  const x = fakeFan({ rate: 48000, seconds: 4, wear: 1, seed: 2 });
  const ref = fingerprint(x, 48000, 'js');
  assert.deepEqual(fingerprint(Float64Array.from(x), 48000, 'wasm'), ref);
  assert.deepEqual(fingerprint(Array.from(x), 48000, 'wasm'), ref);
});

test('the JavaScript path takes over when WebAssembly is off or broken', async () => {
  const x = fakeFan({ rate: 48000, seconds: 4, seed: 3 }), ref = fingerprint(x, 48000, 'js');
  try {
    assert.equal(await useNative(null), false);
    assert.equal(usingNative(), false);
    assert.deepEqual(fingerprint(x, 48000), ref);
    assert.throws(() => fingerprint(x, 48000, 'wasm'));
    const warn = console.warn; console.warn = () => {};
    try { assert.equal(await useNative(new Uint8Array([0, 97, 115, 109, 9, 9])), false); } finally { console.warn = warn; }
    assert.equal(usingNative(), false);
    assert.deepEqual(fingerprint(x, 48000), ref);
    assert.deepEqual(fingerprint(new Float32Array(0), 48000).seconds, 0);
  } finally {
    assert.equal(await useNative(wasmBytes), true);
  }
  assert.equal(usingNative(), true);
});
