#include "dtoa.h"
#include "bignum.h"
#include "libc.h"

typedef union {
    double d;
    uint64_t u;
} d_bits_t;

static uint64_t dbits(double x) {
    d_bits_t v;
    v.d = x;
    return v.u;
}

static const uint64_t POW10U64[18] = {
    1ULL, 10ULL, 100ULL, 1000ULL, 10000ULL, 100000ULL, 1000000ULL,
    10000000ULL, 100000000ULL, 1000000000ULL, 10000000000ULL,
    100000000000ULL, 1000000000000ULL, 10000000000000ULL,
    100000000000000ULL, 1000000000000000ULL, 10000000000000000ULL,
    100000000000000000ULL
};

void dtoa_digits(double x, int prec, char *digits_out, int *decpt) {
    if (prec < 1) prec = 1;
    if (prec > 17) prec = 17;

    uint64_t u = dbits(x);
    int biased_exp = (int)((u >> 52) & 0x7FF);
    uint64_t frac = u & 0xFFFFFFFFFFFFFULL;
    uint64_t m;
    int e2;
    if (biased_exp == 0) {
        m = frac;
        e2 = -1074;
    } else {
        m = frac | (1ULL << 52);
        e2 = biased_exp - 1023 - 52;
    }

    bignum_t r, s;
    bn_set_u64(&r, m);
    bn_set_u64(&s, 1);
    if (e2 >= 0) bn_shl(&r, e2);
    else bn_shl(&s, -e2);

    int k_est = (int)floor(log10(x)) + 1;

    uint64_t q = 0;
    bignum_t r2, s2;
    int attempts;
    for (attempts = 0; attempts < 6; attempts++) {
        int scale = prec - k_est;
        bn_copy(&r2, &r);
        bn_copy(&s2, &s);
        if (scale >= 0) bn_mul_pow10(&r2, scale);
        else bn_mul_pow10(&s2, -scale);
        q = bn_div_topbits(&r2, &s2, 64);
        if (q < POW10U64[prec - 1]) { k_est--; continue; }
        if (q >= POW10U64[prec]) { k_est++; continue; }
        break;
    }

    bignum_t twice_rem;
    bn_copy(&twice_rem, &r2);
    bn_shl(&twice_rem, 1);
    int cmp = bn_cmp(&twice_rem, &s2);
    if (cmp > 0 || (cmp == 0 && (q & 1))) {
        q++;
        if (q >= POW10U64[prec]) {
            q /= 10;
            k_est++;
        }
    }

    for (int i = 0; i < prec; i++) {
        uint64_t divisor = POW10U64[prec - 1 - i];
        digits_out[i] = (char)('0' + (q / divisor) % 10);
    }
    digits_out[prec] = 0;
    *decpt = k_est;
}
