/*
 * Iterative radix-2 decimation-in-time FFT with precomputed twiddle factors,
 * and a Welch power spectrum that feeds real frames through a half-length
 * complex transform.
 */
#include "msc_dsp.h"

static const double TWO_PI = 6.28318530717958647692;

static int log2_exact(int n) {
  int b = 0;
  while ((1 << b) < n) b++;
  return (1 << b) == n ? b : -1;
}

int msc_plan_init(msc_plan *plan, int n) {
  int bits = log2_exact(n);
  if (bits < 2 || bits > 20) return -1;
  int half = n / 2;
  plan->n = n;
  plan->tw_re = (double *)msc_alloc(sizeof(double) * (size_t)half);
  plan->tw_im = (double *)msc_alloc(sizeof(double) * (size_t)half);
  plan->win = (double *)msc_alloc(sizeof(double) * (size_t)n);
  plan->rev = (uint32_t *)msc_alloc(sizeof(uint32_t) * (size_t)half);
  if (!plan->tw_re || !plan->tw_im || !plan->win || !plan->rev) return -1;
  /* Every entry is computed directly (no recurrence), so table error stays
   * at the level of one sin/cos evaluation. */
  for (int k = 0; k < half; k++) {
    double a = (TWO_PI * k) / n;
    plan->tw_re[k] = msc_cos(a);
    plan->tw_im[k] = -msc_sin(a);
  }
  for (int k = 0; k < n; k++) plan->win[k] = 0.5 - 0.5 * msc_cos((TWO_PI * k) / n);
  int rbits = bits - 1;
  for (uint32_t k = 0; k < (uint32_t)half; k++) {
    uint32_t r = 0, v = k;
    for (int b = 0; b < rbits; b++) {
      r = (r << 1) | (v & 1u);
      v >>= 1;
    }
    plan->rev[k] = r;
  }
  return 0;
}

void msc_fft_butterflies(double *re, double *im, int m, const double *tw_re,
                         const double *tw_im, int stride) {
  /* Length-2 stage: the twiddle is 1. */
  for (int i = 0; i + 1 < m; i += 2) {
    double ar = re[i], ai = im[i], br = re[i + 1], bi = im[i + 1];
    re[i] = ar + br; im[i] = ai + bi;
    re[i + 1] = ar - br; im[i + 1] = ai - bi;
  }
  for (int len = 4; len <= m; len <<= 1) {
    int half = len >> 1;
    int step = stride * (m / len); /* twiddle index step for this stage */
    for (int i = 0; i < m; i += len) {
      double *ar = re + i, *ai = im + i, *br = re + i + half, *bi = im + i + half;
      for (int j = 0, t = 0; j < half; j++, t += step) {
        double wr = tw_re[t], wi = tw_im[t];
        double xr = br[j] * wr - bi[j] * wi;
        double xi = br[j] * wi + bi[j] * wr;
        br[j] = ar[j] - xr; bi[j] = ai[j] - xi;
        ar[j] += xr; ai[j] += xi;
      }
    }
  }
}

void msc_fft(double *re, double *im, int m, const double *tw_re,
             const double *tw_im, int stride) {
  for (int i = 1, j = 0; i < m; i++) {
    int bit = m >> 1;
    for (; j & bit; bit >>= 1) j ^= bit;
    j ^= bit;
    if (i < j) {
      double t = re[i]; re[i] = re[j]; re[j] = t;
      t = im[i]; im[i] = im[j]; im[j] = t;
    }
  }
  msc_fft_butterflies(re, im, m, tw_re, tw_im, stride);
}

int msc_spectrum(const msc_plan *plan, const double *x, size_t len, double *out) {
  const int n = plan->n, m = n / 2;
  size_t mark = msc_mark();
  double *zr = (double *)msc_alloc(sizeof(double) * (size_t)m);
  double *zi = (double *)msc_alloc(sizeof(double) * (size_t)m);
  if (!zr || !zi) { msc_release(mark); return -1; }
  for (int k = 0; k < m; k++) out[k] = 0.0;
  const double *w = plan->win, *twr = plan->tw_re, *twi = plan->tw_im;
  const uint32_t *rev = plan->rev;
  int count = 0;
  for (size_t at = 0; at + (size_t)n <= len; at += (size_t)m, count++) {
    const double *f = x + at;
    /* Pack even samples as real, odd as imaginary, straight into
     * bit-reversed order so no separate permutation pass is needed. */
    for (int k = 0; k < m; k++) {
      uint32_t r = rev[k];
      zr[r] = f[2 * k] * w[2 * k];
      zi[r] = f[2 * k + 1] * w[2 * k + 1];
    }
    /* Half-length transform; its twiddles are every other entry of the
     * n-point table. */
    msc_fft_butterflies(zr, zi, m, twr, twi, 2);
    /* Split: E = (Z[k] + conj Z[m-k]) / 2 is the transform of the even
     * samples, O = (Z[k] - conj Z[m-k]) / 2i that of the odd ones, and
     * X[k] = E + W^k O with W = exp(-2 pi i / n). */
    for (int k = 0; k < m; k++) {
      int c = k ? m - k : 0;
      double ar = zr[k], ai = zi[k], br = zr[c], bi = -zi[c];
      double er = 0.5 * (ar + br), ei = 0.5 * (ai + bi);
      double dr = ar - br, di = ai - bi;
      double or_ = 0.5 * di, oi = -0.5 * dr;
      double wr = twr[k], wi = twi[k];
      double xr = er + (or_ * wr - oi * wi);
      double xi = ei + (or_ * wi + oi * wr);
      out[k] += xr * xr + xi * xi;
    }
  }
  double div = count > 1 ? (double)count : 1.0;
  for (int k = 0; k < m; k++) out[k] /= div;
  msc_release(mark);
  return count;
}
