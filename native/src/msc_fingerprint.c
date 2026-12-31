/*
 * The analysis behind engine.js fingerprint(): loudness, band levels, narrow
 * tones and knocking. Each step mirrors the JavaScript reference in
 * engine.js, including its edge cases, so the two agree to rounding error.
 */
#include "msc_dsp.h"

static const double PI = 3.14159265358979323846;
static const double NAN_ = __builtin_nan("");

static double db(double p) { return 10.0 * msc_log10(p + 1e-14); }

/* Quickselect (Hoare partition, median-of-three pivot) for element k. */
static double select_kth(double *a, size_t len, size_t k) {
  size_t lo = 0, hi = len - 1;
  while (hi > lo) {
    size_t mid = lo + (hi - lo) / 2;
    if (a[mid] < a[lo]) { double t = a[mid]; a[mid] = a[lo]; a[lo] = t; }
    if (a[hi] < a[lo]) { double t = a[hi]; a[hi] = a[lo]; a[lo] = t; }
    if (a[hi] < a[mid]) { double t = a[hi]; a[hi] = a[mid]; a[mid] = t; }
    double pivot = a[mid];
    size_t i = lo, j = hi;
    for (;;) {
      while (a[i] < pivot) i++;
      while (pivot < a[j]) j--;
      if (i >= j) break;
      double t = a[i]; a[i] = a[j]; a[j] = t;
      i++; j--;
    }
    /* a[lo..j] <= pivot <= a[j+1..hi] */
    if (k <= j) hi = j; else lo = j + 1;
  }
  return a[k];
}

double msc_median(double *a, size_t len) {
  return len ? select_kth(a, len, len >> 1) : 0.0;
}

size_t msc_find_tones(const double *power, int bins, double hz, double low,
                      double top, double *out_pairs) {
  size_t mark = msc_mark();
  double *d = (double *)msc_alloc(sizeof(double) * (size_t)bins);
  double *around = (double *)msc_alloc(sizeof(double) * (size_t)bins);
  if (!d || !around) { msc_release(mark); return (size_t)-1; }
  for (int i = 0; i < bins; i++) d[i] = db(power[i]);
  size_t found = 0;
  double stop = top / hz;
  for (int i = (int)__builtin_ceil(low / hz); i < stop && i < bins - 2; i++) {
    if (i < 1 || !(d[i] >= d[i - 1] && d[i] > d[i + 1])) continue;
    int reach = (int)msc_round(i * 0.12);
    if (reach < 8) reach = 8;
    int from = i - reach < 1 ? 1 : i - reach;
    int to = i + reach > bins - 1 ? bins - 1 : i + reach;
    size_t n = 0;
    for (int k = from; k <= to; k++) {
      int gap = k > i ? k - i : i - k;
      if (gap > 3) around[n++] = d[k];
    }
    double tall = d[i] - msc_median(around, n);
    if (tall > 9.0) {
      out_pairs[2 * found] = (double)i;
      out_pairs[2 * found + 1] = tall;
      found++;
    }
  }
  msc_release(mark);
  return found;
}

/* JavaScript's `v || fallback` for numbers: 0 and NaN are falsy. */
static double or_else(double v, double fallback) {
  return (v != 0.0 && v == v) ? v : fallback;
}

int msc_knock(const double *x, size_t len, double rate, double *spiky,
              double *rate_hz, double *best_out, double *depth) {
  /* High pass near 800 Hz (one-pole low pass subtracted), then the RMS
   * envelope in 2.5 ms steps. */
  const double a = msc_exp((-2.0 * PI * 800.0) / rate);
  const double b = 1.0 - a;
  const long step = (long)msc_round(rate / 400.0);
  size_t mark = msc_mark();
  size_t cap = step > 0 ? len / (size_t)step : 0;
  double *env = (double *)msc_alloc(sizeof(double) * (cap + 1));
  if (!env) { msc_release(mark); return -1; }
  size_t ne = 0;
  double lp = 0.0, m2 = 0.0, m4 = 0.0, acc = 0.0;
  long count = 0;
  for (size_t i = 0; i < len; i++) {
    lp = a * lp + b * x[i];
    double v = x[i] - lp, v2 = v * v;
    m2 += v2;
    m4 += v2 * v2;
    acc += v2;
    if (step > 0 && ++count == step) {
      env[ne++] = __builtin_sqrt(acc / (double)step);
      acc = 0.0;
      count = 0;
    }
  }
  double nl = (double)len, q = m2 / nl;
  *spiky = (m4 / nl) / (q * q + 1e-30);

  double sum = 0.0;
  for (size_t i = 0; i < ne; i++) sum += env[i];
  double avg = sum / (ne > 1 ? (double)ne : 1.0);
  for (size_t i = 0; i < ne; i++) env[i] -= avg; /* env becomes e */
  double er = rate / (double)step;
  double sq = 0.0;
  for (size_t i = 0; i < ne; i++) sq += env[i] * env[i];
  double power = or_else(sq / (ne > 1 ? (double)ne : 1.0), 1e-30);

  /* Normalised autocorrelation for lags up to 1.2 s (and half the
   * envelope). This double loop is the most expensive part of the knock
   * detector. */
  double max_lag = er * 1.2, half = (double)ne / 2.0;
  size_t nr = 0;
  while ((double)nr <= max_lag && (double)nr < half) nr++;
  double *r = (double *)msc_alloc(sizeof(double) * (nr + 1));
  if (!r) { msc_release(mark); return -1; }
  for (size_t lag = 0; lag < nr; lag++) {
    const double *e0 = env, *e1 = env + lag;
    size_t cnt = ne - lag;
    double s = 0.0;
    for (size_t i = 0; i < cnt; i++) s += e0[i] * e1[i];
    r[lag] = s / (double)cnt / power;
  }

  /* Local maxima from 25 ms upwards. Every multiple of the beat also
   * matches, so take the shortest strong peak and refine with the strongest
   * multiple. */
  double first_lag = msc_round(er / 40.0);
  long strongest = -1, first = -1;
  double best = 0.0;
  if (nr > 1) {
    size_t start = first_lag < 1.0 ? 1 : (first_lag > (double)nr ? nr : (size_t)first_lag);
    for (size_t lag = start; lag + 1 < nr; lag++)
      if (r[lag] > r[lag - 1] && r[lag] >= r[lag + 1])
        if (strongest < 0 || r[lag] > r[strongest]) strongest = (long)lag;
    if (strongest >= 0) {
      best = r[strongest];
      for (size_t lag = start; lag + 1 < nr; lag++)
        if (r[lag] > r[lag - 1] && r[lag] >= r[lag + 1] && r[lag] > 0.6 * best) {
          first = (long)lag;
          break;
        }
    }
  }
  if (first > 0) {
    double mult = msc_round((double)strongest / (double)first);
    if (mult < 1.0) mult = 1.0;
    *rate_hz = (er * mult) / (double)strongest;
  } else {
    *rate_hz = NAN_;
  }
  *best_out = best;
  *depth = __builtin_sqrt(power) / or_else(avg, 1e-30);
  msc_release(mark);
  return 0;
}

msc_result_head *msc_fingerprint(const msc_plan *plan, const double *x,
                                 size_t len, const msc_config *cfg) {
  const int bins = plan->n / 2;
  const int nb = cfg->n_bands;
  /* The result block stays allocated; scratch after it is released. */
  msc_result_head *res = (msc_result_head *)msc_alloc(
      sizeof(msc_result_head) + sizeof(double) * ((size_t)nb + 2u * (size_t)bins));
  if (!res) return 0;
  double *bands = (double *)(res + 1);
  double *tones = bands + nb;
  size_t mark = msc_mark();

  double sum = 0.0, clipped = 0.0;
  for (size_t i = 0; i < len; i++) {
    double v = x[i];
    sum += v * v;
    if ((v < 0 ? -v : v) > 0.985) clipped += 1.0;
  }
  res->level_db = db(sum / (double)len);
  res->clipped = clipped;

  double *p = (double *)msc_alloc(sizeof(double) * (size_t)bins);
  double *scratch = (double *)msc_alloc(sizeof(double) * ((size_t)nb + 1));
  if (!p || !scratch || msc_spectrum(plan, x, len, p) < 0) {
    msc_release(mark);
    return 0;
  }
  const double hz = cfg->rate / (double)plan->n;
  const double top = cfg->high < cfg->rate * 0.45 ? cfg->high : cfg->rate * 0.45;

  /* Band levels: mean power over the bins between c / 2^(1/12) and
   * c * 2^(1/12), in dB. */
  size_t have = 0;
  for (int j = 0; j < nb; j++) {
    double c = cfg->bands[j];
    if (c > top) { bands[j] = NAN_; continue; }
    double lo = c / cfg->semitone / hz;
    if (lo < 1.0) lo = 1.0;
    double hi = (c * cfg->semitone) / hz;
    if (hi < lo + 1.0) hi = lo + 1.0;
    double s = 0.0, k = 0.0;
    for (int i = (int)__builtin_floor(lo); i < hi && i < bins; i++) { s += p[i]; k += 1.0; }
    bands[j] = db(s / k);
    scratch[have++] = bands[j];
  }
  res->mid = msc_median(scratch, have);
  res->n_bands = (double)nb;

  size_t nt = msc_find_tones(p, bins, hz, cfg->low, top, tones);
  int knock = msc_knock(x, len, cfg->rate, &res->spiky, &res->rate_hz, &res->best, &res->depth);
  msc_release(mark);
  if (nt == (size_t)-1 || knock != 0) return 0;
  res->n_tones = (double)nt;
  return res;
}
