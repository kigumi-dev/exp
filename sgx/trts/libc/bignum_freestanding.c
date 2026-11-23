#include "bignum.h"

static void bn_trim(bignum_t *a) {
    while (a->n > 0 && a->d[a->n - 1] == 0) a->n--;
}

void bn_set_u64(bignum_t *a, uint64_t v) {
    a->d[0] = (uint32_t)v;
    a->d[1] = (uint32_t)(v >> 32);
    a->n = 2;
    bn_trim(a);
}

void bn_copy(bignum_t *dst, const bignum_t *src) {
    for (int i = 0; i < src->n; i++) dst->d[i] = src->d[i];
    dst->n = src->n;
}

int bn_is_zero(const bignum_t *a) {
    return a->n == 0;
}

int bn_cmp(const bignum_t *a, const bignum_t *b) {
    if (a->n != b->n) return a->n < b->n ? -1 : 1;
    for (int i = a->n - 1; i >= 0; i--) {
        if (a->d[i] != b->d[i]) return a->d[i] < b->d[i] ? -1 : 1;
    }
    return 0;
}

void bn_sub(bignum_t *a, const bignum_t *b) {
    int64_t borrow = 0;
    int i;
    for (i = 0; i < b->n; i++) {
        int64_t diff = (int64_t)a->d[i] - (int64_t)b->d[i] - borrow;
        if (diff < 0) { diff += (int64_t)1 << 32; borrow = 1; } else borrow = 0;
        a->d[i] = (uint32_t)diff;
    }
    for (; borrow && i < a->n; i++) {
        int64_t diff = (int64_t)a->d[i] - borrow;
        if (diff < 0) { diff += (int64_t)1 << 32; borrow = 1; } else borrow = 0;
        a->d[i] = (uint32_t)diff;
    }
    bn_trim(a);
}

void bn_mul_small(bignum_t *a, uint32_t m) {
    uint64_t carry = 0;
    for (int i = 0; i < a->n; i++) {
        uint64_t prod = (uint64_t)a->d[i] * m + carry;
        a->d[i] = (uint32_t)prod;
        carry = prod >> 32;
    }
    while (carry) {
        a->d[a->n++] = (uint32_t)carry;
        carry >>= 32;
    }
    bn_trim(a);
}

void bn_add_small(bignum_t *a, uint32_t v) {
    uint64_t carry = v;
    int i = 0;
    while (carry) {
        uint64_t sum;
        if (i < a->n) {
            sum = (uint64_t)a->d[i] + carry;
        } else {
            sum = carry;
            a->n = i + 1;
        }
        a->d[i] = (uint32_t)sum;
        carry = sum >> 32;
        i++;
    }
}

void bn_mul_pow10(bignum_t *a, int n) {
    while (n >= 9) { bn_mul_small(a, 1000000000u); n -= 9; }
    static const uint32_t small_pow10[9] = {1, 10, 100, 1000, 10000, 100000, 1000000, 10000000, 100000000};
    if (n > 0) bn_mul_small(a, small_pow10[n]);
}

void bn_set_pow10(bignum_t *a, int n) {
    bn_set_u64(a, 1);
    bn_mul_pow10(a, n);
}

void bn_shl(bignum_t *a, int bits) {
    if (bits <= 0 || a->n == 0) return;
    int limb_shift = bits / 32;
    int bit_shift = bits % 32;
    int old_n = a->n;
    int new_n = old_n + limb_shift + 1;
    for (int i = new_n - 1; i >= 0; i--) {
        uint32_t lo = 0, hi = 0;
        int src = i - limb_shift;
        if (src >= 0 && src < old_n) lo = a->d[src];
        if (bit_shift != 0) {
            int src2 = src - 1;
            if (src2 >= 0 && src2 < old_n) hi = a->d[src2];
            a->d[i] = (lo << bit_shift) | (bit_shift ? (hi >> (32 - bit_shift)) : 0);
        } else {
            a->d[i] = lo;
        }
    }
    a->n = new_n;
    bn_trim(a);
}

static void bn_shr1(bignum_t *a) {
    uint32_t carry = 0;
    for (int i = a->n - 1; i >= 0; i--) {
        uint32_t next_carry = a->d[i] & 1u;
        a->d[i] = (a->d[i] >> 1) | (carry << 31);
        carry = next_carry;
    }
    bn_trim(a);
}

static int clz32(uint32_t x) {
    if (x == 0) return 32;
    return __builtin_clz(x);
}

int bn_bit_length(const bignum_t *a) {
    if (a->n == 0) return 0;
    return (a->n - 1) * 32 + (32 - clz32(a->d[a->n - 1]));
}

uint64_t bn_div_topbits(bignum_t *rem, const bignum_t *denom, int qbits) {
    bignum_t shifted;
    bn_copy(&shifted, denom);
    bn_shl(&shifted, qbits - 1);
    uint64_t quotient = 0;
    for (int bit = qbits - 1; bit >= 0; bit--) {
        if (bn_cmp(rem, &shifted) >= 0) {
            bn_sub(rem, &shifted);
            quotient |= (uint64_t)1 << bit;
        }
        if (bit > 0) bn_shr1(&shifted);
    }
    return quotient;
}
