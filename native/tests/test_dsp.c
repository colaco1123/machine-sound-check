/*
 * Self-contained tests for the DSP core. Reference values come from the host
 * C library (sin, cos, log10, exp) and from a direct DFT in long double.
 */
#define _USE_MATH_DEFINES
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "msc_dsp.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static int failures, checks;

#define CHECK(cond, ...)                                              \
  do {                                                                \
    checks++;                                                         \
    if (!(cond)) {                                                    \
      failures++;                                                     \
      printf("  FAIL %s:%d: ", __FILE__, __LINE__);                   \
      printf(__VA_ARGS__);                                            \
      printf("\n");                                                   \
    }                                                                 \
  } while (0)

static uint64_t rng_state = 1;
static double rnd(void) { /* uniform in [-1, 1) */
  rng_state = (rng_state * 1664525u + 1013904223u) % 4294967296u;
  return (double)rng_state / 2147483648.0 - 1.0;
}

static const long double PI_L = 3.141592653589793238462643383279502884L;

/* ---- math ---------------------------------------------------------------- */

static void test_math(void) {
  double worst_sin = 0, worst_cos = 0, worst_log = 0, worst_exp = 0;
  for (int i = -200000; i <= 200000; i++) {
    double x = i * (8.0 * M_PI / 200000.0);
    double es = fabs(msc_sin(x) - sin(x)), ec = fabs(msc_cos(x) - cos(x));
    if (es > worst_sin) worst_sin = es;
    if (ec > worst_cos) worst_cos = ec;
  }
  for (int i = 0; i <= 200000; i++) {
    double x = pow(10.0, -300.0 + 600.0 * i / 200000.0);
    double ref = log10(x), e = fabs(msc_log10(x) - ref) / fmax(fabs(ref), 1e-300);
    if (e > worst_log) worst_log = e;
  }
  for (int i = 1; i <= 100000; i++) { /* around 1, where log10 is small */
    double x = 1.0 + (i - 50000) * 1e-9;
    if (x == 1.0) continue;
    double ref = log10(x), e = fabs(msc_log10(x) - ref) / fabs(ref);
    if (e > worst_log) worst_log = e;
  }
  for (int i = -100000; i <= 100000; i++) {
    double x = i * 7.0e-3;
    double ref = exp(x), e = fabs(msc_exp(x) - ref) / ref;
    if (e > worst_exp) worst_exp = e;
  }
  printf("  math: max |sin err| %.2e, |cos err| %.2e, log10 rel %.2e, exp rel %.2e\n",
         worst_sin, worst_cos, worst_log, worst_exp);
  CHECK(worst_sin <= 4.5e-16, "sin error %.3e", worst_sin);
  CHECK(worst_cos <= 4.5e-16, "cos error %.3e", worst_cos);
  CHECK(worst_log <= 6.7e-16, "log10 relative error %.3e", worst_log);
  CHECK(worst_exp <= 6.7e-16, "exp relative error %.3e", worst_exp);
  CHECK(isinf(msc_log10(0.0)) && msc_log10(0.0) < 0, "log10(0) should be -inf");
  CHECK(isnan(msc_log10(-1.0)), "log10(-1) should be NaN");
  CHECK(msc_log10(1.0) == 0.0, "log10(1) should be 0");
  CHECK(msc_log10(1000.0) == 3.0 || fabs(msc_log10(1000.0) - 3.0) < 1e-15, "log10(1000)");
  CHECK(fabs(msc_log10(5e-320) - log10(5e-320)) < 1e-13, "log10 of a subnormal");
  /* JavaScript Math.round semantics */
  CHECK(msc_round(2.5) == 3.0 && msc_round(-2.5) == -2.0, "round halves up");
  CHECK(msc_round(0.49999999999999994) == 0.0, "round just below one half");
  CHECK(msc_round(-0.4) == 0.0 && msc_round(7.0) == 7.0, "round small values");
}

/* ---- FFT ----------------------------------------------------------------- */

static void dft(const double *re, const double *im, int n, long double *outr, long double *outi) {
  for (int k = 0; k < n; k++) {
    long double sr = 0, si = 0;
    for (int t = 0; t < n; t++) {
      long double a = -2.0L * PI_L * (long double)((long)k * t % n) / n;
      long double c = cosl(a), s = sinl(a);
      sr += re[t] * c - im[t] * s;
      si += re[t] * s + im[t] * c;
    }
    outr[k] = sr;
    outi[k] = si;
  }
}

static void test_fft_vs_dft(void) {
  for (int n = 4; n <= 1024; n *= 2) {
    size_t mark = msc_mark();
    msc_plan p;
    CHECK(msc_plan_init(&p, n) == 0, "plan %d", n);
    double *re = msc_alloc(sizeof(double) * n), *im = msc_alloc(sizeof(double) * n);
    long double *rr = malloc(sizeof(long double) * n), *ri = malloc(sizeof(long double) * n);
    for (int i = 0; i < n; i++) { re[i] = rnd(); im[i] = rnd(); }
    dft(re, im, n, rr, ri);
    msc_fft(re, im, n, p.tw_re, p.tw_im, 1);
    double err = 0, scale = 0;
    for (int k = 0; k < n; k++) {
      double e = (double)hypotl(re[k] - rr[k], im[k] - ri[k]);
      if (e > err) err = e;
      double m = (double)hypotl(rr[k], ri[k]);
      if (m > scale) scale = m;
    }
    CHECK(err <= 1e-14 * scale * log2(n), "n=%d max error %.3e (scale %.3e)", n, err, scale);
    if (n == 1024) printf("  fft n=1024 vs long double DFT: max error %.2e of peak %.2e\n", err, scale);
    free(rr); free(ri);
    msc_release(mark);
  }
}

static void test_parseval_and_known_inputs(void) {
  const int n = 4096;
  size_t mark = msc_mark();
  msc_plan p;
  msc_plan_init(&p, n);
  double *re = msc_alloc(sizeof(double) * n), *im = msc_alloc(sizeof(double) * n);

  double e_time = 0, e_freq = 0;
  for (int i = 0; i < n; i++) { re[i] = rnd(); im[i] = 0; e_time += re[i] * re[i]; }
  msc_fft(re, im, n, p.tw_re, p.tw_im, 1);
  for (int k = 0; k < n; k++) e_freq += re[k] * re[k] + im[k] * im[k];
  e_freq /= n;
  CHECK(fabs(e_time - e_freq) / e_time < 1e-13, "Parseval: %.17g vs %.17g", e_time, e_freq);

  /* impulse at n0: X[k] = exp(-2 pi i k n0 / n) */
  const int n0 = 37;
  memset(re, 0, sizeof(double) * n); memset(im, 0, sizeof(double) * n);
  re[n0] = 1.0;
  msc_fft(re, im, n, p.tw_re, p.tw_im, 1);
  double worst = 0;
  for (int k = 0; k < n; k++) {
    double a = -2.0 * M_PI * (double)((long)k * n0 % n) / n;
    double e = hypot(re[k] - cos(a), im[k] - sin(a));
    if (e > worst) worst = e;
  }
  CHECK(worst < 1e-13, "impulse spectrum error %.3e", worst);

  /* a sine on bin 100 puts -i n/2 at bin 100 and +i n/2 at bin n-100 */
  for (int i = 0; i < n; i++) { re[i] = sin(2.0 * M_PI * 100.0 * i / n); im[i] = 0; }
  msc_fft(re, im, n, p.tw_re, p.tw_im, 1);
  CHECK(fabs(re[100]) < 1e-10 && fabs(im[100] + n / 2.0) < 1e-10, "sine bin 100: %g %g", re[100], im[100]);
  CHECK(fabs(im[n - 100] - n / 2.0) < 1e-10, "sine mirror bin: %g", im[n - 100]);
  double leak = 0;
  for (int k = 0; k < n; k++)
    if (k != 100 && k != n - 100) leak = fmax(leak, hypot(re[k], im[k]));
  CHECK(leak < 1e-10, "sine leaks %.3e into other bins", leak);
  msc_release(mark);
}

static void test_window_and_plan(void) {
  const int n = 4096;
  size_t mark = msc_mark();
  msc_plan p;
  CHECK(msc_plan_init(&p, n) == 0, "plan 4096");
  double s = 0, s2 = 0, asym = 0;
  for (int k = 0; k < n; k++) { s += p.win[k]; s2 += p.win[k] * p.win[k]; }
  for (int k = 1; k < n; k++) asym = fmax(asym, fabs(p.win[k] - p.win[n - k]));
  CHECK(fabs(s - n / 2.0) < 1e-10, "Hann sum %.15g, want %d", s, n / 2);
  CHECK(fabs(s2 - 3.0 * n / 8.0) < 1e-10, "Hann sum of squares %.15g, want %g", s2, 3.0 * n / 8.0);
  CHECK(p.win[0] == 0.0 && fabs(p.win[n / 2] - 1.0) < 1e-15, "Hann ends");
  CHECK(asym < 1e-15, "Hann asymmetry %.3e", asym);
  int ok = 1;
  for (uint32_t k = 0; k < (uint32_t)n / 2; k++) ok &= p.rev[p.rev[k]] == k;
  CHECK(ok, "bit reversal is an involution");
  msc_release(mark);
  msc_plan bad;
  CHECK(msc_plan_init(&bad, 3) != 0 && msc_plan_init(&bad, 6) != 0 && msc_plan_init(&bad, 2) != 0,
        "bad sizes are refused");
  msc_release(mark);
}

/* The packed real transform must equal |FFT(x w)|^2 from the full complex FFT. */
static void test_spectrum(void) {
  const int n = 4096, len = n * 5 + 123;
  size_t mark = msc_mark();
  msc_plan p;
  msc_plan_init(&p, n);
  double *x = msc_alloc(sizeof(double) * len), *out = msc_alloc(sizeof(double) * n / 2);
  double *ref = msc_alloc(sizeof(double) * n / 2), *re = msc_alloc(sizeof(double) * n),
         *im = msc_alloc(sizeof(double) * n);
  for (int i = 0; i < len; i++) x[i] = rnd() + 0.3 * sin(i * 0.05);
  int frames = msc_spectrum(&p, x, len, out);
  CHECK(frames == (len - n) / (n / 2) + 1, "frames %d", frames);
  memset(ref, 0, sizeof(double) * n / 2);
  for (int f = 0; f < frames; f++) {
    for (int i = 0; i < n; i++) { re[i] = x[f * n / 2 + i] * p.win[i]; im[i] = 0; }
    msc_fft(re, im, n, p.tw_re, p.tw_im, 1);
    for (int k = 0; k < n / 2; k++) ref[k] += re[k] * re[k] + im[k] * im[k];
  }
  double worst = 0, peak = 0;
  for (int k = 0; k < n / 2; k++) {
    ref[k] /= frames;
    worst = fmax(worst, fabs(out[k] - ref[k]));
    peak = fmax(peak, ref[k]);
  }
  CHECK(worst <= 1e-12 * peak, "packed spectrum differs by %.3e (peak %.3e)", worst, peak);
  printf("  packed real spectrum vs complex FFT: max difference %.2e of peak %.2e\n", worst, peak);

  /* shorter than one frame: zeros, and a frame count of 0 */
  CHECK(msc_spectrum(&p, x, n - 1, out) == 0 && out[5] == 0.0, "short input gives zeros");

  /* a 1 kHz tone at 48 kHz peaks at bin round(1000 / (48000 / 4096)) = 85 */
  for (int i = 0; i < 48000 && i < len; i++) x[i] = sin(2 * M_PI * 1000.0 * i / 48000.0);
  msc_spectrum(&p, x, len < 48000 ? len : 48000, out);
  int best = 0;
  for (int k = 1; k < n / 2; k++) if (out[k] > out[best]) best = k;
  CHECK(best == 85, "1 kHz tone peaks at bin %d", best);
  msc_release(mark);
}

static int cmp_double(const void *a, const void *b) {
  double x = *(const double *)a, y = *(const double *)b;
  return (x > y) - (x < y);
}

static void test_median(void) {
  double a[301], b[301];
  for (int len = 1; len <= 301; len += 7) {
    for (int i = 0; i < len; i++) a[i] = b[i] = (double)((int)(rnd() * 20)); /* many ties */
    qsort(b, len, sizeof(double), cmp_double);
    CHECK(msc_median(a, len) == b[len >> 1], "median of %d values", len);
  }
  CHECK(msc_median(a, 0) == 0.0, "median of nothing is 0");
}

/* Port of fakeFan() from engine.js, with the host libm. */
static double *fake_fan(double rate, int seconds, double wear, double gain, uint64_t seed, size_t *len) {
  size_t n = (size_t)(rate * seconds);
  double *out = msc_alloc(sizeof(double) * n);
  uint64_t s = seed;
  double brown = 0, ring = 0;
  long last = 0;
  for (size_t i = 0; i < n; i++) {
    double t = i / rate;
    s = (s * 1664525u + 1013904223u) % 4294967296u;
    double w = (double)s / 2147483648.0 - 1.0;
    brown = 0.97 * brown + 0.03 * w;
    double v = brown * 3 + 0.03 * w + 0.35 * sin(2 * M_PI * 100 * t) + 0.12 * sin(2 * M_PI * 297 * t);
    if (wear > 0) {
      long beat = (long)floor(t * 11);
      if (beat != last) { ring = 1; last = beat; }
      ring *= exp(-1 / (rate * 0.003));
      v += wear * (1.6 * ring * sin(2 * M_PI * 3100 * t) + 0.18 * sin(2 * M_PI * 1740 * t) + 0.12 * w);
    }
    out[i] = (double)(float)(v * gain); /* the page records float32 */
  }
  *len = n;
  return out;
}

static void test_tones_and_knock(void) {
  const double rate = 48000;
  size_t mark = msc_mark(), len;
  msc_plan p;
  msc_plan_init(&p, 4096);
  double *x = fake_fan(rate, 6, 0.0, 0.1, 40, &len);
  for (size_t i = 0; i < len; i++) x[i] += 0.02 * sin(2 * M_PI * 2350.0 * i / rate);
  double *pw = msc_alloc(sizeof(double) * 2048), *pairs = msc_alloc(sizeof(double) * 4096);
  msc_spectrum(&p, x, len, pw);
  double hz = rate / 4096;
  size_t nt = msc_find_tones(pw, 2048, hz, 60, 12000, pairs);
  int seen_2350 = 0, seen_100 = 0;
  for (size_t i = 0; i < nt; i++) {
    double f = pairs[2 * i] * hz;
    if (fabs(f - 2350) < 15 && pairs[2 * i + 1] > 20) seen_2350 = 1;
    if (fabs(f - 100) < 12) seen_100 = 1;
    CHECK(pairs[2 * i + 1] > 9.0, "tone height %.2f should exceed 9 dB", pairs[2 * i + 1]);
  }
  CHECK(seen_2350, "added 2350 Hz whine was found (%zu tones)", nt);
  CHECK(seen_100, "the fan's 100 Hz hum was found");

  double spiky, rate_hz, best, depth;
  msc_knock(x, len, rate, &spiky, &rate_hz, &best, &depth);
  CHECK(spiky < 4.5 && !(best > 0.3 && !isnan(rate_hz) && fabs(rate_hz - 11) < 1),
        "healthy fan should not knock: spiky %.2f rate %.2f best %.2f", spiky, rate_hz, best);

  x = fake_fan(rate, 6, 1.0, 0.1, 30, &len);
  msc_knock(x, len, rate, &spiky, &rate_hz, &best, &depth);
  printf("  worn fan knock: spiky %.2f, repeat %.3f Hz, best %.2f, depth %.2f\n", spiky, rate_hz, best, depth);
  CHECK(fabs(rate_hz - 11) < 0.4 && best > 0.3, "knock rate %.3f (best %.2f), want 11", rate_hz, best);
  CHECK(spiky > 4.5, "worn fan should be spiky: %.2f", spiky);

  /* fewer samples than one envelope step: no knock, no crash */
  msc_knock(x, 10, rate, &spiky, &rate_hz, &best, &depth);
  CHECK(isnan(rate_hz) && best == 0.0, "tiny input has no repeat");
  msc_release(mark);
}

static void test_fingerprint(void) {
  const double rate = 24000;
  size_t mark = msc_mark(), len;
  msc_plan p;
  msc_plan_init(&p, 4096);
  double bands[46];
  double f = 60;
  int nb = 0;
  for (; f < 12000 && nb < 46; f *= pow(2, 1.0 / 6)) bands[nb++] = f * pow(2, 1.0 / 12);
  double *x = fake_fan(rate, 5, 0.0, 0.1, 9, &len);
  msc_config cfg = {rate, pow(2, 1.0 / 12), 60, 12000, bands, nb};
  msc_result_head *r = msc_fingerprint(&p, x, len, &cfg);
  CHECK(r != NULL, "fingerprint ran");
  if (!r) { msc_release(mark); return; }
  const double *b = (const double *)(r + 1);
  double top = rate * 0.45, vals[46];
  int have = 0, nan_ok = 1;
  for (int j = 0; j < nb; j++) {
    if (bands[j] > top) nan_ok &= isnan(b[j]) != 0;
    else { nan_ok &= !isnan(b[j]); vals[have++] = b[j]; }
  }
  CHECK(nb == 46 && (int)r->n_bands == 46, "46 bands (%d)", nb);
  CHECK(nan_ok, "bands above 0.45 x rate are NaN, the rest are numbers");
  qsort(vals, have, sizeof(double), cmp_double);
  CHECK(r->mid == vals[have >> 1], "mid is the upper median of the bands");
  double sum = 0;
  for (size_t i = 0; i < len; i++) sum += x[i] * x[i];
  CHECK(fabs(r->level_db - 10 * log10(sum / len + 1e-14)) < 1e-12, "level %.6f", r->level_db);
  CHECK(r->clipped == 0.0, "nothing clipped");
  msc_release(mark);
}

int main(void) {
  struct { const char *name; void (*fn)(void); } tests[] = {
      {"math functions against libm", test_math},
      {"FFT against a direct DFT", test_fft_vs_dft},
      {"Parseval, impulse and sine", test_parseval_and_known_inputs},
      {"Hann window and plan tables", test_window_and_plan},
      {"Welch spectrum", test_spectrum},
      {"median selection", test_median},
      {"tones and knock detection", test_tones_and_knock},
      {"whole fingerprint", test_fingerprint},
  };
  for (size_t i = 0; i < sizeof tests / sizeof tests[0]; i++) {
    int before = failures;
    printf("%s\n", tests[i].name);
    tests[i].fn();
    printf("  %s\n", failures == before ? "ok" : "FAILED");
  }
  printf("%d checks, %d failed\n", checks, failures);
  return failures ? 1 : 0;
}
