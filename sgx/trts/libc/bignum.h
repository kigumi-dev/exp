#ifndef SGX_LIBC_BIGNUM_H
#define SGX_LIBC_BIGNUM_H

#include <stddef.h>
#include <stdint.h>

/* Arbitrary-precision unsigned integers used for correctly-rounded
 * decimal<->binary64 conversion (strtod and %g/%f/%e formatting).
 * Capacity covers the widest intermediate needed for exponents near
 * +-324 with 17 significant digits (about 1200 bits) plus alignment
 * shifts, with generous headroom. */
#define BN_LIMBS 100

typedef struct {
    uint32_t d[BN_LIMBS];
    int n; /* used limb count; d[n-1] != 0 when n > 0 */
} bignum_t;

void bn_set_u64(bignum_t *a, uint64_t v);
void bn_copy(bignum_t *dst, const bignum_t *src);
int bn_is_zero(const bignum_t *a);
int bn_cmp(const bignum_t *a, const bignum_t *b);
void bn_sub(bignum_t *a, const bignum_t *b); /* a -= b, requires a >= b */
void bn_mul_small(bignum_t *a, uint32_t m);  /* a *= m */
void bn_add_small(bignum_t *a, uint32_t v);  /* a += v */
void bn_mul_pow10(bignum_t *a, int n);       /* a *= 10^n, n >= 0 */
void bn_set_pow10(bignum_t *a, int n);       /* a = 10^n, n >= 0 */
void bn_shl(bignum_t *a, int bits);          /* a <<= bits, bits >= 0 */
int bn_bit_length(const bignum_t *a);

/* Divide rem (numerator) by denom, returning the top qbits bits of the
 * quotient as a plain integer; rem is overwritten with numerator mod denom.
 * Caller must ensure the true quotient fits in qbits bits. */
uint64_t bn_div_topbits(bignum_t *rem, const bignum_t *denom, int qbits);

#endif
