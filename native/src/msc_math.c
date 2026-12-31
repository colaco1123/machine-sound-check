/*
 * The handful of libm functions the analysis needs, written out so the
 * WebAssembly build has no imports. Accuracy target is about one unit in the
 * last place over the ranges the analysis uses; the CTest suite checks each
 * one against the host C library.
 *
 * floor, ceil and sqrt come from compiler builtins, which lower to single
 * f64.floor / f64.ceil / f64.sqrt instructions in WebAssembly.
 */
#include "msc_dsp.h"

typedef union {
  double d;
  uint64_t u;
} bits64;

/* pi/2 split so k * PIO2_HI is exact for the k this code sees (|k| < 2^20). */
static const double PIO2_HI = 1.57079632673412561417e+00;
static const double PIO2_LO = 6.07710050650619224932e-11;
static const double TWO_OVER_PI = 6.36619772367581382433e-01;

/* Taylor series on |r| <= pi/4. The first omitted term is below 1e-22. */
static double sin_kernel(double r) {
  double z = r * r;
  /* Horner form of r - r^3/3! + r^5/5! - ... + r^19/19! */
  double s = -1.0 / 121645100408832000.0;      /* -1/19! */
  s = s * z + 1.0 / 355687428096000.0;          /* 1/17! */
  s = s * z - 1.0 / 1307674368000.0;            /* -1/15! */
  s = s * z + 1.0 / 6227020800.0;               /* 1/13! */
  s = s * z - 1.0 / 39916800.0;                 /* -1/11! */
  s = s * z + 1.0 / 362880.0;                   /* 1/9! */
  s = s * z - 1.0 / 5040.0;                     /* -1/7! */
  s = s * z + 1.0 / 120.0;                      /* 1/5! */
  s = s * z - 1.0 / 6.0;                        /* -1/3! */
  return r + r * z * s;
}

/* 1 - r^2/2! + r^4/4! - ... + r^20/20! */
static double cos_kernel(double r) {
  double z = r * r;
  double c = 1.0 / 2432902008176640000.0;       /* 1/20! */
  c = c * z - 1.0 / 6402373705728000.0;         /* -1/18! */
  c = c * z + 1.0 / 20922789888000.0;           /* 1/16! */
  c = c * z - 1.0 / 87178291200.0;              /* -1/14! */
  c = c * z + 1.0 / 479001600.0;                /* 1/12! */
  c = c * z - 1.0 / 3628800.0;                  /* -1/10! */
  c = c * z + 1.0 / 40320.0;                    /* 1/8! */
  c = c * z - 1.0 / 720.0;                      /* -1/6! */
  c = c * z + 1.0 / 24.0;                       /* 1/4! */
  /* 1 - z/2 loses the low bits of z/2 when z is large; keep them apart. */
  double hz = 0.5 * z, w = 1.0 - hz;
  return w + (((1.0 - w) - hz) + z * z * c);
}

/* r = x - k pi/2, returns the quadrant k mod 4. */
static int reduce(double x, double *r) {
  double k = msc_round(x * TWO_OVER_PI);
  *r = (x - k * PIO2_HI) - k * PIO2_LO;
  return (int)((int64_t)k & 3);
}

double msc_sin(double x) {
  double r;
  switch (reduce(x, &r)) {
    case 0: return sin_kernel(r);
    case 1: return cos_kernel(r);
    case 2: return -sin_kernel(r);
    default: return -cos_kernel(r);
  }
}

double msc_cos(double x) {
  double r;
  switch (reduce(x, &r)) {
    case 0: return cos_kernel(r);
    case 1: return -sin_kernel(r);
    case 2: return -cos_kernel(r);
    default: return sin_kernel(r);
  }
}

static const double LN2_HI = 6.93147180369123816490e-01; /* low 32 bits zero */
static const double LN2_LO = 1.90821492927058770002e-10;
static const double INV_LN2 = 1.44269504088896338700e+00;
static const double INV_LN10 = 4.34294481903251827651e-01;

double msc_log(double x) {
  if (!(x > 0.0)) return x == 0.0 ? -1.0 / 0.0 : (x - x) / 0.0; /* -inf, NaN */
  bits64 b = {x};
  int e = 0;
  if ((b.u >> 52) == 0) { /* subnormal: scale into the normal range */
    b.d = x * 18014398509481984.0; /* 2^54 */
    e = -54;
  }
  if ((b.u >> 52) >= 0x7ff) return x; /* +inf */
  e += (int)(b.u >> 52) - 1023;
  b.u = (b.u & 0x000fffffffffffffULL) | 0x3ff0000000000000ULL; /* m in [1,2) */
  double m = b.d;
  if (m > 1.41421356237309504880) {
    m *= 0.5;
    e += 1;
  }
  /* ln m = 2 atanh(s), s = (m-1)/(m+1), |s| <= 0.1716 so s^2 <= 0.0295. */
  double f = m - 1.0, s = f / (m + 1.0), z = s * s;
  double t = 1.0 / 25.0;
  t = t * z + 1.0 / 23.0;
  t = t * z + 1.0 / 21.0;
  t = t * z + 1.0 / 19.0;
  t = t * z + 1.0 / 17.0;
  t = t * z + 1.0 / 15.0;
  t = t * z + 1.0 / 13.0;
  t = t * z + 1.0 / 11.0;
  t = t * z + 1.0 / 9.0;
  t = t * z + 1.0 / 7.0;
  t = t * z + 1.0 / 5.0;
  t = t * z + 1.0 / 3.0;
  /* 2 atanh(s) = 2s + 2 s^3 t = f - s f + 2 s^3 t  (since 2s = f - s f) */
  double lnm = f - (s * f - 2.0 * s * z * t);
  double de = (double)e;
  return de * LN2_HI + (de * LN2_LO + lnm);
}

double msc_log10(double x) { return msc_log(x) * INV_LN10; }

double msc_exp(double x) {
  if (x != x) return x;
  if (x > 709.78) return 1.0 / 0.0;
  if (x < -745.2) return 0.0;
  double k = msc_round(x * INV_LN2);
  double r = (x - k * LN2_HI) - k * LN2_LO; /* |r| <= 0.347 */
  /* Taylor to r^18/18!; first omitted term is below 1e-24. */
  double p = 1.0 / 6402373705728000.0;
  p = p * r + 1.0 / 355687428096000.0;
  p = p * r + 1.0 / 20922789888000.0;
  p = p * r + 1.0 / 1307674368000.0;
  p = p * r + 1.0 / 87178291200.0;
  p = p * r + 1.0 / 6227020800.0;
  p = p * r + 1.0 / 479001600.0;
  p = p * r + 1.0 / 39916800.0;
  p = p * r + 1.0 / 3628800.0;
  p = p * r + 1.0 / 362880.0;
  p = p * r + 1.0 / 40320.0;
  p = p * r + 1.0 / 5040.0;
  p = p * r + 1.0 / 720.0;
  p = p * r + 1.0 / 120.0;
  p = p * r + 1.0 / 24.0;
  p = p * r + 1.0 / 6.0;
  p = p * r + 0.5;
  double y = 1.0 + (r + r * r * p);
  /* Scale by 2^k in two steps so subnormal results do not overflow the
   * exponent field. */
  int ki = (int)k;
  int k1 = ki / 2, k2 = ki - k1;
  bits64 s1 = {0}, s2 = {0};
  s1.u = (uint64_t)(k1 + 1023) << 52;
  s2.u = (uint64_t)(k2 + 1023) << 52;
  return y * s1.d * s2.d;
}

double msc_round(double x) {
  double f = __builtin_floor(x);
  return (x - f >= 0.5) ? f + 1.0 : f;
}
