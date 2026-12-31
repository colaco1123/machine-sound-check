// Turns a recording into a small fingerprint and compares fingerprints.
// Only fingerprints are stored, never audio. No DOM code in here.
import { loadDsp } from './dsp.js';

const SIZE = 4096;
const LOW = 60, HIGH = 12000;

/** In place radix 2 FFT. */
export function fft(re, im) {
  const n = re.length;
  for (let i = 1, j = 0; i < n; i++) {
    let bit = n >> 1;
    for (; j & bit; bit >>= 1) j ^= bit;
    j ^= bit;
    if (i < j) { [re[i], re[j]] = [re[j], re[i]]; [im[i], im[j]] = [im[j], im[i]]; }
  }
  for (let len = 2; len <= n; len <<= 1) {
    const a = (-2 * Math.PI) / len, half = len / 2, cr = Math.cos(a), ci = Math.sin(a);
    for (let i = 0; i < n; i += len) {
      let wr = 1, wi = 0;
      for (let k = i; k < i + half; k++) {
        const xr = re[k + half] * wr - im[k + half] * wi, xi = re[k + half] * wi + im[k + half] * wr;
        re[k + half] = re[k] - xr; im[k + half] = im[k] - xi; re[k] += xr; im[k] += xi;
        const t = wr * cr - wi * ci; wi = wr * ci + wi * cr; wr = t;
      }
    }
  }
}
/** Average power spectrum with a Hann window and half overlap (Welch). */
export function spectrum(x, size = SIZE) {
  const out = new Float64Array(size / 2), win = Float64Array.from({ length: size }, (_, i) => 0.5 - 0.5 * Math.cos((2 * Math.PI * i) / size));
  let count = 0;
  for (let at = 0; at + size <= x.length; at += size / 2, count++) {
    const re = new Float64Array(size), im = new Float64Array(size);
    for (let i = 0; i < size; i++) re[i] = x[at + i] * win[i];
    fft(re, im);
    for (let i = 0; i < size / 2; i++) out[i] += re[i] * re[i] + im[i] * im[i];
  }
  return out.map((v) => v / Math.max(1, count));
}
const db = (p) => 10 * Math.log10(p + 1e-14);
const median = (a) => { const s = [...a].sort((x, y) => x - y); return s.length ? s[s.length >> 1] : 0; };
const mean = (a) => a.reduce((x, y) => x + y, 0) / Math.max(1, a.length);
const round = (v) => Math.round(v * 10) / 10;

export const BANDS = (() => { // six per octave
  const out = [];
  for (let f = LOW; f < HIGH; f *= 2 ** (1 / 6)) out.push(f * 2 ** (1 / 12));
  return out;
})();

// The analysis also exists as C compiled to WebAssembly (native/, dsp.wasm).
// It loads in the background; until it is ready, or if it cannot load, the
// JavaScript below does the same work.
let dsp = null, generation = 0;
/** Load dsp.wasm from source (URL or bytes), or pass null to switch it off. Resolves to whether it is in use. */
export function useNative(source = new URL('./dsp.wasm', import.meta.url)) {
  const mine = ++generation;
  if (!source) { dsp = null; return Promise.resolve(false); }
  return loadDsp(source).then((d) => { if (mine === generation) dsp = d; return !!d && mine === generation; });
}
export const nativeReady = useNative();
export const usingNative = () => !!dsp;

/**
 * Everything fingerprint() measures, before rounding. engine: 'auto' uses
 * WebAssembly when loaded, 'js' forces the JavaScript path, 'wasm' insists
 * on WebAssembly.
 */
export function analyse(samples, rate, engine = 'auto') {
  if (engine !== 'js' && dsp) {
    try {
      const r = dsp.analyse(samples, rate, { size: SIZE, bands: BANDS, semitone: 2 ** (1 / 12), low: LOW, high: HIGH });
      if (r) return r;
    } catch (e) { console.warn(e); }
  }
  if (engine === 'wasm') throw new Error('WebAssembly analysis is not available');
  return analyseJS(samples, rate);
}

export function fingerprint(samples, rate, engine = 'auto') {
  const n = samples.length, hz = rate / SIZE, r = analyse(samples, rate, engine);
  return {
    level: round(r.level), clipped: r.clipped / n, seconds: n / rate,
    bands: r.bands.map((v) => (v === null ? null : round(v - r.mid))),
    tones: r.tones.map(([i, tall]) => [Math.round(i * hz), round(tall)]).sort((a, b) => b[1] - a[1]).slice(0, 40),
    spiky: round(r.spiky), repeat: r.best > 0.3 ? round(r.rateHz) : null, depth: Math.round(r.depth * 100) / 100,
  };
}

function analyseJS(samples, rate) {
  const x = samples, n = x.length;
  let sum = 0, clipped = 0;
  for (const v of x) { sum += v * v; if (Math.abs(v) > 0.985) clipped++; }
  const hz = rate / SIZE, p = spectrum(x);
  const top = Math.min(HIGH, rate * 0.45);
  const bands = BANDS.map((c) => {
    if (c > top) return null;
    const a = Math.max(1, c / 2 ** (1 / 12) / hz), b = Math.max(a + 1, (c * 2 ** (1 / 12)) / hz);
    let s = 0, k = 0;
    for (let i = Math.floor(a); i < b && i < p.length; i++) { s += p[i]; k++; }
    return db(s / k);
  });
  // Remove overall loudness, so holding the phone a bit closer does not count as a change.
  const mid = median(bands.filter((v) => v !== null));
  return { level: db(sum / n), clipped, bands, mid, tones: findTones(p, hz, top), ...knocking(x, rate) };
}

/** Narrow peaks standing well above their surroundings: [spectrum bin, height in dB]. */
function findTones(p, hz, top) {
  const d = Array.from(p, db), out = [];
  for (let i = Math.ceil(LOW / hz); i < top / hz && i < d.length - 2; i++) {
    if (!(d[i] >= d[i - 1] && d[i] > d[i + 1])) continue;
    const reach = Math.max(8, Math.round(i * 0.12)), around = [];
    for (let k = Math.max(1, i - reach); k <= Math.min(d.length - 1, i + reach); k++) if (Math.abs(k - i) > 3) around.push(d[k]);
    const tall = d[i] - median(around);
    if (tall > 9) out.push([i, tall]);
  }
  return out;
}

/** How spiky the sound is, and how often the spikes repeat. */
function knocking(x, rate) {
  // High pass near 800 Hz, where clicks stand out from hum, then the outline of the loudness.
  const a = Math.exp((-2 * Math.PI * 800) / rate), step = Math.round(rate / 400), env = [];
  let lp = 0, m2 = 0, m4 = 0, acc = 0;
  for (let i = 0; i < x.length; i++) {
    lp = a * lp + (1 - a) * x[i];
    const v = x[i] - lp; m2 += v * v; m4 += v ** 4; acc += v * v;
    if ((i + 1) % step === 0) { env.push(Math.sqrt(acc / step)); acc = 0; }
  }
  const spiky = (m4 / x.length) / ((m2 / x.length) ** 2 + 1e-30), avg = mean(env), e = env.map((v) => v - avg), er = rate / step;
  const power = mean(e.map((v) => v * v)) || 1e-30;
  const r = [], peaks = [];
  for (let lag = 0; lag <= er * 1.2 && lag < e.length / 2; lag++) { let s = 0; for (let i = 0; i + lag < e.length; i++) s += e[i] * e[i + lag]; r[lag] = s / (e.length - lag) / power; }
  for (let lag = Math.round(er / 40); lag < r.length - 1; lag++) if (r[lag] > r[lag - 1] && r[lag] >= r[lag + 1]) peaks.push(lag);
  // Every multiple of the beat also matches. Take the shortest strong one, then use the
  // strongest multiple to measure it more finely.
  const strongest = peaks.reduce((x, y) => (r[y] > r[x] ? y : x), peaks[0]), best = peaks.length ? r[strongest] : 0;
  const first = peaks.find((l) => r[l] > 0.6 * best);
  const rateHz = first ? (er * Math.max(1, Math.round(strongest / first))) / strongest : null;
  return { spiky, rateHz, best, depth: Math.sqrt(power) / (avg || 1e-30) };
}

export function problems(f) {
  if (f.seconds < 3) return 'That was too short. Record at least 5 seconds.';
  if (f.level < -65) return 'Almost nothing was heard. Move closer, and check the microphone is not covered.';
  if (f.clipped > 0.002) return 'That was too loud for the microphone. Move a little further away.';
  return null;
}

/** healthy: fingerprints from when the machine was fine. */
export function compare(healthy, now) {
  const usual = BANDS.map((_, i) => { const v = healthy.map((f) => f.bands[i]).filter((x) => x != null); return v.length ? mean(v) : null; });
  const spread = BANDS.map((_, i) => { const v = healthy.map((f) => f.bands[i]).filter((x) => x != null); return v.length ? Math.max(...v) - Math.min(...v) : 0; });
  const diff = BANDS.map((_, i) => (usual[i] == null || now.bands[i] == null ? null : now.bands[i] - usual[i]));
  // Anything inside 2 dB, or inside the machine's own usual wander, is not a change.
  const extra = diff.map((d, i) => (d == null ? null : Math.max(0, Math.abs(d) - Math.max(2, spread[i]))));
  const known = extra.filter((v) => v != null), change = Math.sqrt(mean(known.map((v) => v * v)));
  const zone = (a, b) => mean(diff.filter((d, i) => d != null && BANDS[i] >= a && BANDS[i] < b));

  const notes = []; let points = change > 5 ? 2 : change > 2 ? 1 : 0;
  const tallest = (f, hz) => Math.max(0, ...f.tones.filter(([t]) => Math.abs(t - hz) <= Math.max(25, hz * 0.03)).map((t) => t[1]));
  const fresh = now.tones.filter(([hz, tall]) => tall > 14 && healthy.every((f) => tallest(f, hz) < tall - 9))
    .filter(([hz], i, all) => all.findIndex(([o]) => Math.abs(o - hz) < 60) === i).slice(0, 3);
  if (fresh.length) {
    points += fresh[0][1] > 22 ? 2 : 1;
    notes.push(`A new steady tone at ${list(fresh.map(([hz]) => hz + ' Hz'))}. A whine that was not there before often comes from a bearing, a gear, a loose part or a changed speed.`);
  }
  const spikyBefore = Math.max(...healthy.map((f) => f.spiky)), deepBefore = Math.max(...healthy.map((f) => f.depth));
  if (now.spiky > Math.max(4.5, spikyBefore * 1.5) || (now.repeat && now.depth > Math.max(0.35, deepBefore * 1.7))) {
    points += 2;
    notes.push(now.repeat ? `Knocking or clicking that repeats about ${now.repeat} times a second. Look for something loose, rubbing or chipped that turns at that rate.`
      : 'More sharp clicks or crackles than before. Look for something loose or grit in the machine.');
  }
  const top = zone(3000, HIGH), bottom = zone(LOW, 200);
  if (top > 5) { points += top > 9 ? 2 : 1; notes.push('More hiss or scraping in the high notes. Dry bearings, rubbing or an air leak can sound like this.'); }
  if (bottom > 5) { points += 1; notes.push('More low rumble. Check that it stands level, the load is balanced and the mounts are tight.'); }
  if (!notes.length && points) notes.push('The mix of low and high notes has shifted, but there is no single clear cause. Check that the speed, the load and the phone position match your first recordings.');
  return { level: points >= 3 ? 'different' : points >= 1 ? 'some' : 'same', change: round(change), notes, usual, spread };
}
const list = (a) => (a.length < 2 ? a.join('') : a.slice(0, -1).join(', ') + ' and ' + a.at(-1));

/** A made up fan for the demo and the tests. wear runs from 0 (healthy) to 1. */
export function fakeFan({ rate = 48000, seconds = 8, wear = 0, gain = 0.1, seed = 1 }) {
  let s = seed; const rnd = () => { s = (s * 1664525 + 1013904223) % 4294967296; return s / 2147483648 - 1; };
  const out = new Float32Array(rate * seconds); let brown = 0, ring = 0, last = 0;
  for (let i = 0; i < out.length; i++) {
    const t = i / rate, w = rnd();
    brown = 0.97 * brown + 0.03 * w;
    let v = brown * 3 + 0.03 * w + 0.35 * Math.sin(2 * Math.PI * 100 * t) + 0.12 * Math.sin(2 * Math.PI * 297 * t);
    if (wear) {
      const beat = Math.floor(t * 11);
      if (beat !== last) { ring = 1; last = beat; }
      ring *= Math.exp(-1 / (rate * 0.003));
      v += wear * (1.6 * ring * Math.sin(2 * Math.PI * 3100 * t) + 0.18 * Math.sin(2 * Math.PI * 1740 * t) + 0.12 * w);
    }
    out[i] = v * gain;
  }
  return out;
}
