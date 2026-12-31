// Loads dsp.wasm (built from native/) and wraps it for engine.js.
// Resolves to null when WebAssembly is missing or the file cannot be loaded,
// so the caller can keep using the JavaScript path. Never throws.

async function bytesOf(source) {
  if (source instanceof ArrayBuffer || ArrayBuffer.isView(source)) return source;
  const url = source instanceof URL ? source : new URL(source, import.meta.url);
  if (url.protocol === 'file:') { // Node, for the tests and the benchmark
    const { readFile } = await import('node:fs/promises');
    return readFile(url);
  }
  const res = await fetch(url);
  if (!res.ok) throw new Error(`${url}: ${res.status}`);
  return res.arrayBuffer();
}

export async function loadDsp(source) {
  try {
    if (typeof WebAssembly !== 'object') return null;
    const { instance } = await WebAssembly.instantiate(await bytesOf(source), {});
    return wrap(instance.exports);
  } catch (e) {
    if (typeof console !== 'undefined') console.warn('dsp.wasm not used:', e?.message || e);
    return null;
  }
}

function wrap(w) {
  // Views go stale when memory grows, so make them after each allocation.
  const f64 = (ptr, n) => new Float64Array(w.memory.buffer, ptr, n);
  return {
    /** Raw analysis in the same shape as analyseJS() in engine.js, or null. */
    analyse(samples, rate, { size, bands, semitone, low, high }) {
      const n = samples.length;
      const x = w.msc_prepare(n, bands.length, size);
      if (!x) return null;
      f64(x, n).set(samples);
      f64(w.msc_bands(), bands.length).set(bands);
      const r = w.msc_analyse(rate, semitone, low, high);
      if (!r) return null;
      const head = f64(r, 9), nb = head[8], nt = head[7];
      const body = f64(r + 9 * 8, nb + 2 * nt);
      const tones = [];
      for (let i = 0; i < nt; i++) tones.push([body[nb + 2 * i], body[nb + 2 * i + 1]]);
      return {
        level: head[0], clipped: head[1], mid: head[2], spiky: head[3],
        rateHz: Number.isNaN(head[4]) ? null : head[4], best: head[5], depth: head[6],
        bands: Array.from(body.subarray(0, nb), (v) => (Number.isNaN(v) ? null : v)), tones,
      };
    },
    /** In place complex FFT, for the parity tests. */
    fft(re, im) {
      const n = re.length, p = w.msc_scratch(2 * n);
      if (!p) throw new Error('out of memory');
      f64(p, n).set(re); f64(p + 8 * n, n).set(im);
      if (w.msc_fft_inplace(p, p + 8 * n, n) !== 0) throw new Error('bad FFT size');
      re.set(f64(p, n)); im.set(f64(p + 8 * n, n));
    },
    /** Welch power spectrum, for the parity tests. */
    spectrum(x, size) {
      const n = x.length, p = w.msc_scratch(n + size / 2);
      if (!p) throw new Error('out of memory');
      f64(p, n).set(x);
      if (w.msc_power_spectrum(p, n, size, p + 8 * n) < 0) throw new Error('bad spectrum size');
      return f64(p + 8 * n, size / 2).slice();
    },
  };
}
