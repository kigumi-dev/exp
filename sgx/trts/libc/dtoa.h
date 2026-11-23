#ifndef SGX_LIBC_DTOA_H
#define SGX_LIBC_DTOA_H

#include <stddef.h>

/* Correctly-rounded decimal digits of a finite, nonzero, positive double.
 * Writes exactly `prec` (1..17) ASCII digits (no sign, no point) into
 * digits_out (must hold at least 18 bytes, gets NUL-terminated) and sets
 * *decpt such that the value equals 0.<digits> * 10^*decpt. */
void dtoa_digits(double x, int prec, char *digits_out, int *decpt);

#endif
