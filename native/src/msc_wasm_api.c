/*
 * Entry points exported to JavaScript (see dsp.js). Pointers are byte
 * offsets into the module's linear memory; all buffers are float64.
 *
 * Call order for one recording:
 *   x = msc_prepare(n, n_bands, fft_size)   write n samples at x
 *   b = msc_bands()                          write the band centres at b
 *   r = msc_analyse(rate, semitone, low, high)
 * msc_prepare keeps the FFT plan between calls while the size is unchanged.
 */
#include "msc_dsp.h"

#if defined(__wasm__)
#define EXPORT(name) __attribute__((export_name(#name)))
#else
#define EXPORT(name)
#endif

static msc_plan plan;
static int plan_ok;
static size_t plan_mark; /* arena top right after the plan */
static double *input, *band_buf;
static size_t input_len;
static int band_count;

static int ensure_plan(int size) {
  if (plan_ok && plan.n == size) {
    msc_release(plan_mark);
    return 0;
  }
  msc_release(0);
  plan_ok = msc_plan_init(&plan, size) == 0;
  plan_mark = msc_mark();
  return plan_ok ? 0 : -1;
}

EXPORT(msc_prepare)
double *msc_prepare(int n, int n_bands, int fft_size) {
  input = band_buf = 0;
  if (n <= 0 || n_bands < 0 || ensure_plan(fft_size) != 0) return 0;
  input = (double *)msc_alloc(sizeof(double) * (size_t)n);
  band_buf = (double *)msc_alloc(sizeof(double) * ((size_t)n_bands + 1));
  if (!input || !band_buf) return input = band_buf = 0;
  input_len = (size_t)n;
  band_count = n_bands;
  return input;
}

EXPORT(msc_bands)
double *msc_bands(void) { return band_buf; }

EXPORT(msc_analyse)
double *msc_analyse(double rate, double semitone, double low, double high) {
  if (!input || !band_buf || !(rate > 0)) return 0;
  msc_config cfg = {rate, semitone, low, high, band_buf, band_count};
  return (double *)msc_fingerprint(&plan, input, input_len, &cfg);
}

/* Lower-level entry points for the parity tests. */

/* Drops the cached plan and everything else in the arena. */
EXPORT(msc_scratch)
double *msc_scratch(int n_doubles) {
  plan_ok = 0;
  msc_release(0);
  return n_doubles > 0 ? (double *)msc_alloc(sizeof(double) * (size_t)n_doubles) : 0;
}

/* Complex FFT of length n on buffers from msc_scratch. Returns 0 on success. */
EXPORT(msc_fft_inplace)
int msc_fft_inplace(double *re, double *im, int n) {
  size_t mark = msc_mark();
  msc_plan p;
  if (n < 4 || msc_plan_init(&p, n) != 0) { msc_release(mark); return -1; }
  msc_fft(re, im, n, p.tw_re, p.tw_im, 1);
  msc_release(mark);
  return 0;
}

/* Welch spectrum of x (len samples) into out (size/2 doubles). */
EXPORT(msc_power_spectrum)
int msc_power_spectrum(const double *x, int len, int size, double *out) {
  size_t mark = msc_mark();
  msc_plan p;
  int frames = -1;
  if (len >= 0 && msc_plan_init(&p, size) == 0) frames = msc_spectrum(&p, x, (size_t)len, out);
  msc_release(mark);
  return frames;
}
