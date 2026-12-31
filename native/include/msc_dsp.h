/*
 * Signal processing core of the machine sound checker.
 *
 * Builds as a native static library (for the CTest suite) and as a
 * freestanding WebAssembly module that engine.js calls. It depends on no C
 * library: the few transcendental functions it needs are in msc_math.c and
 * all memory comes from a bump arena (msc_arena.c).
 */
#ifndef MSC_DSP_H
#define MSC_DSP_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- math (msc_math.c) --------------------------------------------------- */
double msc_sin(double x);
double msc_cos(double x);
double msc_exp(double x);
double msc_log(double x);
double msc_log10(double x);
/* Rounds like JavaScript's Math.round: halves go towards +infinity. */
double msc_round(double x);

/* ---- arena (msc_arena.c) ------------------------------------------------- */
/* 16-byte aligned allocation; returns NULL when memory cannot grow. */
void *msc_alloc(size_t bytes);
/* Everything allocated after the mark is released by msc_release(mark). */
size_t msc_mark(void);
void msc_release(size_t mark);

/* ---- FFT (msc_fft.c) ----------------------------------------------------- */
/*
 * Tables for a transform size n (power of two, 4 <= n <= 2^20):
 *   tw_re[k] + i tw_im[k] = exp(-2 pi i k / n), k < n/2
 *   win[k]   = periodic Hann window, 0.5 - 0.5 cos(2 pi k / n)
 *   rev[k]   = bit reversal of k over log2(n/2) bits, k < n/2
 *              (used by the real-input transform, which runs at size n/2)
 */
typedef struct {
  int n;
  double *tw_re, *tw_im, *win;
  uint32_t *rev;
} msc_plan;

/* Fills *plan from the arena. Returns 0 on success, -1 on a bad size or
 * when memory runs out. */
int msc_plan_init(msc_plan *plan, int n);

/*
 * In-place complex FFT of length m (power of two). tw points to a table of
 * exp(-2 pi i k / T) for k < T/2 with T = m * stride.
 */
void msc_fft(double *re, double *im, int m, const double *tw_re,
             const double *tw_im, int stride);

/* Same, but the input is already in bit-reversed order. */
void msc_fft_butterflies(double *re, double *im, int m, const double *tw_re,
                         const double *tw_im, int stride);

/*
 * Welch power spectrum: Hann window of plan->n samples, hop of n/2, power
 * |X[k]|^2 for k < n/2 averaged over the frames (divided by max(1, frames)).
 * Each frame is transformed as n/2 complex points (even samples in the real
 * part, odd samples in the imaginary part) and then split, which halves the
 * work of a plain n-point transform. out must hold n/2 doubles.
 * Returns the number of frames, or -1 when scratch memory runs out.
 */
int msc_spectrum(const msc_plan *plan, const double *x, size_t len,
                 double *out);

/* ---- fingerprint (msc_fingerprint.c) ------------------------------------- */

/* Upper median (element len/2 of the sorted values); reorders a. */
double msc_median(double *a, size_t len);

typedef struct {
  double level_db;  /* 10 log10(mean square + 1e-14) */
  double clipped;   /* count of samples with |x| > 0.985 */
  double mid;       /* upper median of the bands that exist */
  double spiky;     /* kurtosis of the 800 Hz high-passed signal */
  double rate_hz;   /* knock repeat rate, NaN when there is none */
  double best;      /* autocorrelation height of the strongest repeat */
  double depth;     /* envelope standard deviation / envelope mean */
  double n_tones;
  double n_bands;
  /* followed in memory by n_bands band levels in dB (NaN = above the
   * usable top frequency), then n_tones pairs of (spectrum bin, height dB) */
} msc_result_head;

typedef struct {
  double rate;      /* sample rate, Hz */
  double semitone;  /* 2^(1/12), band half width ratio */
  double low;       /* lowest frequency for tones, Hz */
  double high;      /* highest frequency for bands and tones, Hz */
  const double *bands; /* band centre frequencies, Hz */
  int n_bands;
} msc_config;

/* Runs the whole analysis. The result lives in the arena until the next
 * release. Returns NULL when memory runs out. */
msc_result_head *msc_fingerprint(const msc_plan *plan, const double *x,
                                 size_t len, const msc_config *cfg);

/* Parts of msc_fingerprint, exposed for the tests.
 * msc_find_tones writes (bin, height) pairs and returns how many, or
 * (size_t)-1 when scratch memory runs out. msc_knock returns 0, or -1 when
 * scratch memory runs out. */
size_t msc_find_tones(const double *power, int bins, double hz, double low,
                      double top, double *out_pairs);
int msc_knock(const double *x, size_t len, double rate, double *spiky,
              double *rate_hz, double *best, double *depth);

#ifdef __cplusplus
}
#endif
#endif
