#include "libc.h"

typedef union {
    double d;
    uint64_t u;
} d_bits_t;

static double make_double(uint64_t u) {
    d_bits_t v;
    v.u = u;
    return v.d;
}

static uint64_t double_bits(double x) {
    d_bits_t v;
    v.d = x;
    return v.u;
}

int abs(int x) {
    return x < 0 ? -x : x;
}

long labs(long x) {
    return x < 0 ? -x : x;
}

long long llabs(long long x) {
    return x < 0 ? -x : x;
}

double fabs(double x) {
    return make_double(double_bits(x) & ~(1ULL << 63));
}

double sqrt(double x) {
    /* -fno-builtin can lower __builtin_sqrt back to a call to "sqrt", which
     * would recurse into this function; emit the hardware instruction directly. */
    double result;
    __asm__("sqrtsd %1, %0" : "=x"(result) : "x"(x));
    return result;
}

double trunc(double x) {
    uint64_t u = double_bits(x);
    int biased_exp = (int)((u >> 52) & 0x7FF);
    int e = biased_exp - 1023;
    if (biased_exp == 0x7FF) return x;
    if (e >= 52) return x;
    if (e < 0) return make_double(u & (1ULL << 63));
    uint64_t mask = ~((1ULL << (52 - e)) - 1);
    return make_double(u & mask);
}

double floor(double x) {
    double t = trunc(x);
    if (x < 0.0 && t != x) return t - 1.0;
    return t;
}

double ceil(double x) {
    double t = trunc(x);
    if (x > 0.0 && t != x) return t + 1.0;
    return t;
}

double round(double x) {
    double t = trunc(x);
    double diff = x - t;
    if (x >= 0.0) {
        if (diff >= 0.5) t += 1.0;
    } else {
        if (diff <= -0.5) t -= 1.0;
    }
    return t;
}

double fmod(double x, double y) {
    uint64_t ux = double_bits(x), uy = double_bits(y);
    int ex = (int)((ux >> 52) & 0x7FF);
    int ey = (int)((uy >> 52) & 0x7FF);
    if (ey == 0x7FF && (uy & 0xFFFFFFFFFFFFFULL) != 0) return x + y; /* y is nan */
    if (ex == 0x7FF) return make_double(ux | 0x7FF8000000000000ULL); /* x is inf or nan -> nan */
    if (ey == 0x7FF) return x; /* y is inf, x finite */
    if (y == 0.0 || x != x || y != y) return make_double(0x7FF8000000000000ULL);
    if (x == 0.0) return x;
    double ax = fabs(x), ay = fabs(y);
    if (ax < ay) return x;
    double q = trunc(ax / ay);
    double r = ax - q * ay;
    if (r >= ay) r -= ay;
    if (r < 0.0) r += ay;
    return (x < 0.0) ? -r : r;
}

/* exp(r) for |r| <= ln2/2 via Taylor series; 14 terms give < 1e-16 relative error. */
static double exp_small(double r) {
    double term = 1.0;
    double sum = 1.0;
    for (int n = 1; n <= 17; n++) {
        term *= r / (double)n;
        sum += term;
    }
    return sum;
}

double exp(double x) {
    if (x != x) return x;
    if (x > 709.782712893384) return make_double(0x7FF0000000000000ULL); /* overflow -> +inf */
    if (x < -708.3964185322641) return 0.0; /* underflow -> 0 (subnormal results not produced) */
    const double ln2_hi = 6.93147180369123816490e-01;
    const double ln2_lo = 1.90821492927058770002e-10;
    const double log2e = 1.4426950408889634;
    double kf = round(x * log2e);
    int k = (int)kf;
    double r = x - kf * ln2_hi - kf * ln2_lo;
    double result = exp_small(r);
    int e = k + 1023;
    if (e < 1) return 0.0;
    if (e > 2046) return make_double(0x7FF0000000000000ULL);
    return result * make_double((uint64_t)e << 52);
}

/* log(m) for m in [1,2) via atanh series on f=(m-1)/(m+1); ~12 terms for < 1e-16. */
static double log1_2(double m) {
    double f = (m - 1.0) / (m + 1.0);
    double f2 = f * f;
    double term = f;
    double sum = f;
    for (int n = 1; n <= 12; n++) {
        term *= f2;
        sum += term / (double)(2 * n + 1);
    }
    return 2.0 * sum;
}

double log(double x) {
    if (x != x || x < 0.0) return make_double(0x7FF8000000000000ULL);
    if (x == 0.0) return make_double(0xFFF0000000000000ULL); /* -inf */
    uint64_t u = double_bits(x);
    int biased_exp = (int)((u >> 52) & 0x7FF);
    if (biased_exp == 0x7FF) return x; /* +inf or nan */
    int e;
    uint64_t mant;
    if (biased_exp == 0) {
        /* subnormal: normalize by scaling up */
        double xs = x * 4503599627370496.0; /* 2^52 */
        uint64_t us = double_bits(xs);
        e = (int)((us >> 52) & 0x7FF) - 1023 - 52;
        mant = us & 0xFFFFFFFFFFFFFULL;
    } else {
        e = biased_exp - 1023;
        mant = u & 0xFFFFFFFFFFFFFULL;
    }
    double m = make_double(mant | ((uint64_t)1023 << 52)); /* m in [1,2) */
    const double ln2 = 6.93147180559945309417e-01;
    return (double)e * ln2 + log1_2(m);
}

double log2(double x) {
    const double log2e = 1.4426950408889634;
    return log(x) * log2e;
}

double log10(double x) {
    const double log10e = 0.4342944819032518;
    return log(x) * log10e;
}

double pow(double x, double y) {
    if (y == 0.0) return 1.0;
    if (x != x || y != y) return make_double(0x7FF8000000000000ULL);
    if (x == 1.0) return 1.0;
    if (y == 1.0) return x;
    double ay = fabs(y);
    double ty = trunc(y);
    bool y_is_int = (ty == y) && ay < 1e18;
    long long yi = y_is_int ? (long long)ty : 0;
    if (x == 0.0) {
        if (y < 0.0) return make_double(0x7FF0000000000000ULL);
        if (y_is_int && (yi & 1) && double_bits(x) >> 63) return -0.0;
        return 0.0;
    }
    if (y_is_int) {
        double base = x;
        bool neg_exp = yi < 0;
        unsigned long long n = neg_exp ? (unsigned long long)(-yi) : (unsigned long long)yi;
        double result = 1.0;
        double b = base;
        while (n) {
            if (n & 1) result *= b;
            b *= b;
            n >>= 1;
        }
        return neg_exp ? 1.0 / result : result;
    }
    if (x < 0.0) return make_double(0x7FF8000000000000ULL);
    if (y == 0.5) return sqrt(x);
    if (y == -0.5) return 1.0 / sqrt(x);
    return exp(y * log(x));
}
