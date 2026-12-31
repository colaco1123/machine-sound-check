# Is my machine wearing out?

Record a fan, pump or washing machine while it runs well, then again in a few weeks. The page tells you what changed: new whines, knocks, hiss or rumble. It runs in the browser with nothing to install and no account.

**[Open it](https://colaco1123.github.io/machine-sound-check/)**

![A chart comparing a healthy fan with a worn one](docs/screenshot.png)

The built in demo, which uses made up sounds.

## How it works

- Three healthy recordings of 8 seconds set the normal range.
- Each recording becomes a small fingerprint: 46 loudness bands, narrow tones, and how often sharp sounds repeat.
- Overall loudness is removed, so holding the phone a bit closer does not count as a change.
- The browser's voice call noise removal is switched off, because it would erase the steady hum of a motor.

## What it cannot do

- It hears change, not causes. It cannot say that a bearing has failed.
- It has been tested on generated sounds, not yet on real failing machines. Reports from real ones are welcome.
- A different speed, load, room or phone position also changes the sound.
- If a machine smells hot, sparks or trips the power, switch it off whatever this page says.

## Privacy

There is no server, no tracking and no cookies. Sound is measured on your device and never stored or sent. Only the fingerprint is kept, in your browser.

## Run it yourself

There is no build step. The compiled `dsp.wasm` is committed, so the page works when served straight from the folder.

```bash
npm start   # serves the folder at http://localhost:8080
npm test    # needs Node 20 or later
```

The tests check the frequency maths against a direct calculation, and the comparison against generated healthy and worn fans, louder and quieter recordings, and bad recordings.

## Native analysis core (C and WebAssembly)

The analysis that turns 8 seconds of sound into a fingerprint (windowed FFTs, band levels, tone search and knock detection) is also written in C11 in `native/` and compiled to a 10.7 kB WebAssembly module, `dsp.wasm`. `engine.js` loads it in the background and uses it for `fingerprint()` once it is ready. If WebAssembly is missing or the file fails to load, the original JavaScript does the same work, so the page never depends on it. The JavaScript stays as the reference implementation.

What the C code does:

- Iterative radix-2 FFT with precomputed twiddle, window and bit reversal tables. Each 4096-sample frame is transformed as 2048 complex points (even samples in one component, odd samples in the other) and then split, which halves the transform work.
- Welch power spectrum, 46 band levels, tone peaks (median of the surroundings by quickselect instead of a full sort) and the knock detector (800 Hz high pass, envelope, autocorrelation).
- No C library: sin, cos, exp and log10 are written out in `native/src/msc_math.c` and checked against the host libm (largest errors in the last run: 1.1e-16 absolute for sin and cos, 2.5e-16 relative for log10, 2.2e-16 relative for exp). Memory comes from a bump arena that grows the WebAssembly memory as needed. The module has no imports.

Results match the JavaScript within these tolerances, checked by `tests/native.test.mjs`:

| Field | Unrounded | In the fingerprint |
| --- | --- | --- |
| level, band levels, tone heights | 1e-9 dB | 0.1 dB (one rounding step) |
| tone frequencies | same spectrum bins | same |
| spiky, repeat | 1e-12 relative, 1e-9 Hz | 0.1 |
| depth | 1e-12 relative | 0.01 |
| clipped, seconds | exact | exact |

`node native/bench.mjs` measures the actual gap: over 36 synthetic clips (44.1, 48 and 24 kHz, wear 0 to 1, 3 seeds) the largest unrounded differences were 2.5e-13 dB for band levels, 1.6e-13 dB for tone heights and 4.4e-16 relative for spiky, with the same tone bins and repeat rates. The rounded fingerprints were identical in all 36 clips.

Speed, from `node native/bench.mjs` on Node 22.24 (median of 30 runs of `fingerprint()` on an 8 s, 48 kHz synthetic worn fan (`fakeFan`), after 5 warm-up runs):

| Path | Median |
| --- | --- |
| JavaScript | 73.69 ms |
| WebAssembly | 11.97 ms |

That is 6.2 times faster; three runs of the script on this build gave 6.0 to 6.2. Browser timings will differ.

Build and test (needs clang 18 with the wasm32 target and wasm-ld, CMake 3.16 or later):

```bash
cmake -S native -B native/build && cmake --build native/build
ctest --test-dir native/build --output-on-failure   # FFT against a direct DFT, Parseval, sine and impulse inputs, window sums, math functions, tones, knocks
sh native/build-wasm.sh                             # rewrites dsp.wasm; the build is byte for byte reproducible
npm test                                            # parity tests, then the app tests on WebAssembly and again on JavaScript
node native/bench.mjs                               # speed and largest differences
```

CI builds the C tests, rebuilds `dsp.wasm`, fails if it differs from the committed file, and runs the JavaScript tests on the rebuilt module.

## Related tools

- [What was that light in the sky?](https://github.com/colaco1123/sky-light-finder)
- [Will solar work on my roof?](https://github.com/colaco1123/roof-solar-check)
- [Which cable is the slow one?](https://github.com/colaco1123/slow-cable-finder)

## Credits

[Atkinson Hyperlegible Next](https://www.brailleinstitute.org/freefont/) by the Braille Institute (OFL).

MIT licence. Built by Shay Colaco.
