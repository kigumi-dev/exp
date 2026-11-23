#include "libc.h"
#include "errno.h"
#include "bignum.h"
#include <limits.h>

typedef union {
    double d;
    uint64_t u;
} d_bits_t;

static double frombits(uint64_t u) {
    d_bits_t v;
    v.u = u;
    return v.d;
}

static int is_space(int c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\v' || c == '\f' || c == '\r';
}

static int hex_digit(int c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static int u64_bit_length(uint64_t v) {
    return v == 0 ? 0 : 64 - __builtin_clzll(v);
}

/* round R/S (exact positive rational) to the nearest double, ties to even. */
static double ratio_to_double(bignum_t *r_in, bignum_t *s_in, int neg) {
    if (bn_is_zero(r_in)) return neg ? -0.0 : 0.0;

    int e_shift = bn_bit_length(r_in) - bn_bit_length(s_in) - 53;
    uint64_t q = 0;
    bignum_t rem, denom;

    for (int attempt = 0; attempt < 8; attempt++) {
        bignum_t r2, s2;
        bn_copy(&r2, r_in);
        bn_copy(&s2, s_in);
        if (e_shift <= 0) bn_shl(&r2, -e_shift);
        else bn_shl(&s2, e_shift);
        bn_copy(&rem, &r2);
        bn_copy(&denom, &s2);
        q = bn_div_topbits(&rem, &denom, 64);
        int bl = u64_bit_length(q);
        if (bl == 53) break;
        e_shift += bl - 53;
    }

    int unbiased_exp = e_shift + 52;

    if (unbiased_exp < -1022) {
        e_shift = -1074;
        bignum_t r2, s2;
        bn_copy(&r2, r_in);
        bn_copy(&s2, s_in);
        bn_shl(&r2, -e_shift);
        bn_copy(&rem, &r2);
        bn_copy(&denom, &s2);
        q = bn_div_topbits(&rem, &denom, 64);

        bignum_t twice;
        bn_copy(&twice, &rem);
        bn_shl(&twice, 1);
        int cmp = bn_cmp(&twice, &denom);
        if (cmp > 0 || (cmp == 0 && (q & 1))) q++;

        uint64_t sign_bit = (uint64_t)neg << 63;
        if (q == 0) return frombits(sign_bit);
        if (q >= (1ULL << 52)) return frombits(sign_bit | (1ULL << 52));
        return frombits(sign_bit | q);
    }

    if (unbiased_exp > 1023) return frombits(((uint64_t)neg << 63) | 0x7FF0000000000000ULL);

    bignum_t twice;
    bn_copy(&twice, &rem);
    bn_shl(&twice, 1);
    int cmp = bn_cmp(&twice, &denom);
    if (cmp > 0 || (cmp == 0 && (q & 1))) {
        q++;
        if (q >= (1ULL << 53)) {
            q >>= 1;
            unbiased_exp++;
            if (unbiased_exp > 1023) return frombits(((uint64_t)neg << 63) | 0x7FF0000000000000ULL);
        }
    }

    uint64_t mantissa = q & 0xFFFFFFFFFFFFFULL;
    uint64_t exp_field = (uint64_t)(unbiased_exp + 1023);
    return frombits(((uint64_t)neg << 63) | (exp_field << 52) | mantissa);
}

#define STRTOD_DIGIT_CAP 50

static int ieq(char a, char b) {
    if (a >= 'A' && a <= 'Z') a += 'a' - 'A';
    if (b >= 'A' && b <= 'Z') b += 'a' - 'A';
    return a == b;
}

static int match_ci(const char *s, const char *word) {
    size_t i = 0;
    for (; word[i]; i++) {
        if (!ieq(s[i], word[i])) return 0;
    }
    return (int)i;
}

double strtod(const char *restrict nptr, char **restrict endptr) {
    const char *s = nptr;
    while (is_space((unsigned char)*s)) s++;

    int neg = 0;
    if (*s == '+' || *s == '-') { neg = (*s == '-'); s++; }

    if (match_ci(s, "infinity")) {
        s += 8;
        if (endptr) *endptr = (char *)s;
        return frombits(((uint64_t)neg << 63) | 0x7FF0000000000000ULL);
    }
    if (match_ci(s, "inf")) {
        s += 3;
        if (endptr) *endptr = (char *)s;
        return frombits(((uint64_t)neg << 63) | 0x7FF0000000000000ULL);
    }
    if (match_ci(s, "nan")) {
        s += 3;
        if (*s == '(') {
            const char *p = s + 1;
            while (*p && *p != ')') p++;
            if (*p == ')') s = p + 1;
        }
        if (endptr) *endptr = (char *)s;
        return frombits(((uint64_t)neg << 63) | 0x7FF8000000000000ULL);
    }

    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
        const char *p = s + 2;
        bignum_t m;
        bn_set_u64(&m, 0);
        int nd = 0, ndigits_total = 0, frac_hex = 0;
        int hd;
        while ((hd = hex_digit((unsigned char)*p)) >= 0) {
            if (nd < STRTOD_DIGIT_CAP) { bn_mul_small(&m, 16); bn_add_small(&m, (uint32_t)hd); nd++; }
            ndigits_total++;
            p++;
        }
        if (*p == '.') {
            p++;
            while ((hd = hex_digit((unsigned char)*p)) >= 0) {
                if (nd < STRTOD_DIGIT_CAP) { bn_mul_small(&m, 16); bn_add_small(&m, (uint32_t)hd); nd++; frac_hex++; }
                ndigits_total++;
                p++;
            }
        }
        if (ndigits_total > 0 && (*p == 'p' || *p == 'P')) {
            const char *pe = p + 1;
            int esign = 1;
            if (*pe == '+' || *pe == '-') { esign = (*pe == '-') ? -1 : 1; pe++; }
            if (*pe >= '0' && *pe <= '9') {
                long exp10 = 0;
                while (*pe >= '0' && *pe <= '9') {
                    if (exp10 < 1000000) exp10 = exp10 * 10 + (*pe - '0');
                    pe++;
                }
                long e2 = esign * exp10 - (long)frac_hex * 4;
                if (endptr) *endptr = (char *)pe;
                bignum_t r, sden;
                bn_copy(&r, &m);
                bn_set_u64(&sden, 1);
                if (e2 >= 0) {
                    if (e2 > 4000) return frombits(((uint64_t)neg << 63) | 0x7FF0000000000000ULL);
                    bn_shl(&r, (int)e2);
                } else {
                    if (-e2 > 4000) return neg ? -0.0 : 0.0;
                    bn_shl(&sden, (int)-e2);
                }
                return ratio_to_double(&r, &sden, neg);
            }
        }
    }

    bignum_t d;
    bn_set_u64(&d, 0);
    long e10 = 0;
    int nd = 0;
    int any_digits = 0;

    while (*s >= '0' && *s <= '9') {
        any_digits = 1;
        if (nd < STRTOD_DIGIT_CAP) { bn_mul_small(&d, 10); bn_add_small(&d, (uint32_t)(*s - '0')); nd++; }
        else e10++;
        s++;
    }
    if (*s == '.') {
        s++;
        while (*s >= '0' && *s <= '9') {
            any_digits = 1;
            if (nd < STRTOD_DIGIT_CAP) { bn_mul_small(&d, 10); bn_add_small(&d, (uint32_t)(*s - '0')); nd++; e10--; }
            s++;
        }
    }

    if (!any_digits) {
        if (endptr) *endptr = (char *)nptr;
        return 0.0;
    }

    if (*s == 'e' || *s == 'E') {
        const char *pe = s + 1;
        int esign = 1;
        if (*pe == '+' || *pe == '-') { esign = (*pe == '-') ? -1 : 1; pe++; }
        if (*pe >= '0' && *pe <= '9') {
            long exp10 = 0;
            while (*pe >= '0' && *pe <= '9') {
                if (exp10 < 1000000) exp10 = exp10 * 10 + (*pe - '0');
                pe++;
            }
            e10 += esign * exp10;
            s = pe;
        }
    }

    if (endptr) *endptr = (char *)s;

    if (bn_is_zero(&d)) return neg ? -0.0 : 0.0;
    if (e10 > 400) return frombits(((uint64_t)neg << 63) | 0x7FF0000000000000ULL);
    if (e10 < -400) return neg ? -0.0 : 0.0;

    bignum_t r, sden;
    bn_copy(&r, &d);
    bn_set_u64(&sden, 1);
    if (e10 >= 0) bn_mul_pow10(&r, (int)e10);
    else bn_mul_pow10(&sden, (int)-e10);
    return ratio_to_double(&r, &sden, neg);
}

float strtof(const char *restrict nptr, char **restrict endptr) {
    return (float)strtod(nptr, endptr);
}

static unsigned long long parse_uint(const char *restrict s, char **restrict endptr, int base,
                                      int *neg_out, int *overflow_out) {
    const char *start = s;
    while (is_space((unsigned char)*s)) s++;
    int neg = 0;
    if (*s == '+' || *s == '-') { neg = (*s == '-'); s++; }

    if ((base == 0 || base == 16) && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
        s += 2;
        base = 16;
    } else if (base == 0) {
        base = (*s == '0') ? 8 : 10;
    }

    unsigned long long acc = 0;
    int any = 0, overflow = 0;
    for (;;) {
        int c = (unsigned char)*s;
        int digit;
        if (c >= '0' && c <= '9') digit = c - '0';
        else if (c >= 'a' && c <= 'z') digit = c - 'a' + 10;
        else if (c >= 'A' && c <= 'Z') digit = c - 'A' + 10;
        else break;
        if (digit >= base) break;
        any = 1;
        if (acc > (ULLONG_MAX - (unsigned)digit) / (unsigned)base) overflow = 1;
        acc = acc * (unsigned)base + (unsigned)digit;
        s++;
    }

    if (!any) {
        if (endptr) *endptr = (char *)start;
        *neg_out = 0;
        *overflow_out = 0;
        return 0;
    }
    if (endptr) *endptr = (char *)s;
    *neg_out = neg;
    *overflow_out = overflow;
    return acc;
}

long strtol(const char *restrict s, char **restrict endptr, int base) {
    int neg, overflow;
    unsigned long long acc = parse_uint(s, endptr, base, &neg, &overflow);
    unsigned long long limit = neg ? (unsigned long long)LONG_MAX + 1ULL : (unsigned long long)LONG_MAX;
    if (overflow || acc > limit) {
        *__errno_location() = ERANGE;
        return neg ? LONG_MIN : LONG_MAX;
    }
    return neg ? -(long)acc : (long)acc;
}

long long strtoll(const char *restrict s, char **restrict endptr, int base) {
    int neg, overflow;
    unsigned long long acc = parse_uint(s, endptr, base, &neg, &overflow);
    unsigned long long limit = neg ? (unsigned long long)LLONG_MAX + 1ULL : (unsigned long long)LLONG_MAX;
    if (overflow || acc > limit) {
        *__errno_location() = ERANGE;
        return neg ? LLONG_MIN : LLONG_MAX;
    }
    return neg ? -(long long)acc : (long long)acc;
}

unsigned long strtoul(const char *restrict s, char **restrict endptr, int base) {
    int neg, overflow;
    unsigned long long acc = parse_uint(s, endptr, base, &neg, &overflow);
    if (overflow) {
        *__errno_location() = ERANGE;
        return ULONG_MAX;
    }
    return neg ? (unsigned long)(-(long)acc) : (unsigned long)acc;
}

unsigned long long strtoull(const char *restrict s, char **restrict endptr, int base) {
    int neg, overflow;
    unsigned long long acc = parse_uint(s, endptr, base, &neg, &overflow);
    if (overflow) {
        *__errno_location() = ERANGE;
        return ULLONG_MAX;
    }
    return neg ? (unsigned long long)(-(long long)acc) : acc;
}

int atoi(const char *s) {
    return (int)strtol(s, NULL, 10);
}
