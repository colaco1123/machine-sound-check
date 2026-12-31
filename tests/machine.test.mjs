import test from 'node:test';
import assert from 'node:assert/strict';
import { fft, spectrum, fingerprint, compare, problems, fakeFan, nativeReady, useNative } from '../engine.js';

// By default these run on the WebAssembly analysis; MSC_ENGINE=js runs them on the JavaScript one.
if (process.env.MSC_ENGINE === 'js') await useNative(null); else await nativeReady;

const RATE = 48000;
const near = (a, b, tol) => assert.ok(Math.abs(a - b) <= tol, `got ${a}, wanted ${b}`);
const fan = (o) => fakeFan({ rate: RATE, seconds: 6, ...o });
const healthy = [1, 2, 3].map((seed) => fingerprint(fan({ seed }), RATE));
const mix = (x, f) => x.map((v, i) => v + f(i / RATE));

test('FFT matches a slow, direct transform', () => {
  const n = 64, x = Array.from({ length: n }, (_, i) => Math.sin(i * i)), re = Float64Array.from(x), im = new Float64Array(n);
  fft(re, im);
  for (let k = 0; k < n; k++) {
    let a = 0, b = 0;
    x.forEach((v, i) => { a += v * Math.cos((2 * Math.PI * k * i) / n); b -= v * Math.sin((2 * Math.PI * k * i) / n); });
    near(re[k], a, 1e-9); near(im[k], b, 1e-9);
  }
});

test('a pure tone lands on the right frequency', () => {
  const p = spectrum(Float32Array.from({ length: RATE }, (_, i) => Math.sin((2 * Math.PI * 1000 * i) / RATE)));
  near(p.indexOf(Math.max(...p)) * RATE / 4096, 1000, 12);
});

test('a healthy fan sounds the same again', () => {
  for (const seed of [10, 11, 12, 13]) assert.equal(compare(healthy, fingerprint(fan({ seed }), RATE)).level, 'same');
});

test('holding the phone closer or further is not a change', () => {
  for (const gain of [0.02, 0.05, 0.25]) assert.equal(compare(healthy, fingerprint(fan({ seed: 20, gain }), RATE)).level, 'same');
});

test('a worn fan is clearly different, with the right knock rate and tone', () => {
  const r = compare(healthy, fingerprint(fan({ seed: 30, wear: 1 }), RATE));
  assert.equal(r.level, 'different');
  const rate = +r.notes.join(' ').match(/about ([\d.]+) times/)[1];
  near(rate, 11, 0.4);
});

test('a new whine is named by its frequency', () => {
  const r = compare(healthy, fingerprint(mix(fan({ seed: 40 }), (t) => 0.02 * Math.sin(2 * Math.PI * 2350 * t)), RATE));
  assert.notEqual(r.level, 'same');
  near(+r.notes[0].match(/(\d+) Hz/)[1], 2350, 15);
});

test('a phone that records at 44100 instead of 48000 still agrees', () => {
  assert.equal(compare(healthy, fingerprint(fakeFan({ rate: 44100, seconds: 6, seed: 50 }), 44100)).level, 'same');
});

test('bad recordings are caught', () => {
  assert.match(problems(fingerprint(new Float32Array(RATE * 5), RATE)), /nothing/i);
  assert.match(problems(fingerprint(fan({ seconds: 2 }), RATE)), /short/i);
  assert.match(problems(fingerprint(fan({ gain: 3 }).map((v) => Math.max(-1, Math.min(1, v))), RATE)), /loud/i);
  assert.equal(problems(healthy[0]), null);
});

test('fingerprints are small and survive being saved', () => {
  const text = JSON.stringify(healthy[0]);
  assert.ok(text.length < 3000, `${text.length} characters`);
  assert.equal(compare(healthy.map((f) => JSON.parse(JSON.stringify(f))), JSON.parse(text)).level, 'same');
});
