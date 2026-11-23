#include "libc.h"
#include "dtoa.h"

typedef union {
    double d;
    uint64_t u;
} d_bits_t;

static uint64_t dbits(double x) {
    d_bits_t v;
    v.d = x;
    return v.u;
}

static int is_nan(double x) {
    uint64_t u = dbits(x);
    return ((u >> 52) & 0x7FF) == 0x7FF && (u & 0xFFFFFFFFFFFFFULL) != 0;
}

static int is_inf(double x) {
    uint64_t u = dbits(x);
    return ((u >> 52) & 0x7FF) == 0x7FF && (u & 0xFFFFFFFFFFFFFULL) == 0;
}

static int is_neg(double x) {
    return (dbits(x) >> 63) != 0;
}

typedef struct {
    char *buf;
    size_t size;
    size_t pos;
} sink_t;

static void put_char(sink_t *sk, char c) {
    if (sk->pos < sk->size) sk->buf[sk->pos] = c;
    sk->pos++;
}

static void put_str(sink_t *sk, const char *s, size_t n) {
    for (size_t i = 0; i < n; i++) put_char(sk, s[i]);
}

static void put_padded(sink_t *sk, const char *s, size_t n, int width, int zero_pad) {
    int pad = width - (int)n;
    char padc = zero_pad ? '0' : ' ';
    for (int i = 0; i < pad; i++) put_char(sk, padc);
    put_str(sk, s, n);
}

/* digits are written least-significant-first into buf (size >= 20), returns length */
static int u64_to_dec(uint64_t v, char *buf) {
    int n = 0;
    if (v == 0) { buf[n++] = '0'; return n; }
    while (v) { buf[n++] = (char)('0' + v % 10); v /= 10; }
    return n;
}

static int u64_to_hex(uint64_t v, char *buf) {
    static const char digits[] = "0123456789abcdef";
    int n = 0;
    if (v == 0) { buf[n++] = '0'; return n; }
    while (v) { buf[n++] = digits[v & 0xF]; v >>= 4; }
    return n;
}

static void reverse(char *s, int n) {
    for (int i = 0, j = n - 1; i < j; i++, j--) {
        char t = s[i]; s[i] = s[j]; s[j] = t;
    }
}

static void emit_uint(sink_t *sk, uint64_t v, int base, int width, int zero_pad) {
    char tmp[24];
    int n = (base == 16) ? u64_to_hex(v, tmp) : u64_to_dec(v, tmp);
    reverse(tmp, n);
    put_padded(sk, tmp, (size_t)n, width, zero_pad);
}

static void emit_int(sink_t *sk, int64_t v, int width, int zero_pad) {
    char tmp[24];
    int neg = v < 0;
    uint64_t mag = neg ? (uint64_t)(-(v + 1)) + 1u : (uint64_t)v;
    int n = u64_to_dec(mag, tmp);
    reverse(tmp, n);
    if (neg) {
        put_char(sk, '-');
        put_padded(sk, tmp, (size_t)n, width - 1, zero_pad);
    } else {
        put_padded(sk, tmp, (size_t)n, width, zero_pad);
    }
}

static void emit_special_float(sink_t *sk, double x) {
    if (is_nan(x)) { put_str(sk, "nan", 3); return; }
    if (is_neg(x)) put_char(sk, '-');
    put_str(sk, "inf", 3);
}

static void emit_g(sink_t *sk, double x, int prec) {
    if (prec < 1) prec = 1;
    if (prec > 17) prec = 17;
    if (is_nan(x) || is_inf(x)) { emit_special_float(sk, x); return; }
    if (is_neg(x)) put_char(sk, '-');
    if (x == 0.0) {
        put_char(sk, '0');
        return;
    }
    double ax = is_neg(x) ? -x : x;
    char digits[18];
    int decpt;
    dtoa_digits(ax, prec, digits, &decpt);
    int exp_val = decpt - 1;

    if (exp_val < -4 || exp_val >= prec) {
        char out[32];
        int m = 0;
        out[m++] = digits[0];
        int frac_len = prec - 1;
        while (frac_len > 0 && digits[frac_len] == '0') frac_len--;
        if (frac_len > 0) {
            out[m++] = '.';
            for (int i = 1; i <= frac_len; i++) out[m++] = digits[i];
        }
        put_str(sk, out, (size_t)m);
        put_char(sk, 'e');
        put_char(sk, exp_val < 0 ? '-' : '+');
        int ae = exp_val < 0 ? -exp_val : exp_val;
        char ebuf[8];
        int en = u64_to_dec((uint64_t)ae, ebuf);
        reverse(ebuf, en);
        if (en < 2) put_char(sk, '0');
        put_str(sk, ebuf, (size_t)en);
    } else if (decpt <= 0) {
        put_char(sk, '0');
        char frac[24];
        int fn = 0;
        for (int i = 0; i < -decpt; i++) frac[fn++] = '0';
        for (int i = 0; i < prec; i++) frac[fn++] = digits[i];
        while (fn > 0 && frac[fn - 1] == '0') fn--;
        if (fn > 0) {
            put_char(sk, '.');
            put_str(sk, frac, (size_t)fn);
        }
    } else {
        put_str(sk, digits, (size_t)decpt);
        int fn = prec - decpt;
        if (fn > 0) {
            char frac[24];
            for (int i = 0; i < fn; i++) frac[i] = digits[decpt + i];
            while (fn > 0 && frac[fn - 1] == '0') fn--;
            if (fn > 0) {
                put_char(sk, '.');
                put_str(sk, frac, (size_t)fn);
            }
        }
    }
}

/* %f and %e are not in the Kigumi runtime's format list; %g/%.17g above are
 * the ones required to be glibc-exact. These reuse dtoa_digits's correctly
 * rounded output up to 17 significant digits and pad any further requested
 * digits with '0' rather than glibc's exact binary tail -- a known gap for
 * precisions beyond ~17 significant digits. */
static void emit_f(sink_t *sk, double x, int prec) {
    if (prec < 0) prec = 6;
    if (is_nan(x) || is_inf(x)) { emit_special_float(sk, x); return; }
    if (is_neg(x)) put_char(sk, '-');
    double ax = is_neg(x) ? -x : x;
    if (ax == 0.0) {
        put_char(sk, '0');
        if (prec > 0) {
            put_char(sk, '.');
            for (int i = 0; i < prec; i++) put_char(sk, '0');
        }
        return;
    }
    char digits[18];
    int decpt;
    dtoa_digits(ax, 17, digits, &decpt);
    if (decpt <= 0) {
        put_char(sk, '0');
        if (prec > 0) {
            put_char(sk, '.');
            int lead = -decpt;
            if (lead > prec) lead = prec;
            for (int i = 0; i < lead; i++) put_char(sk, '0');
            int idx = 0;
            for (int i = lead; i < prec; i++) put_char(sk, idx < 17 ? digits[idx++] : '0');
        }
    } else {
        int idx = 0;
        for (int i = 0; i < decpt; i++) put_char(sk, idx < 17 ? digits[idx++] : '0');
        if (prec > 0) {
            put_char(sk, '.');
            for (int i = 0; i < prec; i++) put_char(sk, idx < 17 ? digits[idx++] : '0');
        }
    }
}

static void emit_e(sink_t *sk, double x, int prec) {
    if (prec < 0) prec = 6;
    if (is_nan(x) || is_inf(x)) { emit_special_float(sk, x); return; }
    if (is_neg(x)) put_char(sk, '-');
    double ax = is_neg(x) ? -x : x;
    if (ax == 0.0) {
        put_char(sk, '0');
        if (prec > 0) {
            put_char(sk, '.');
            for (int i = 0; i < prec; i++) put_char(sk, '0');
        }
        put_str(sk, "e+00", 4);
        return;
    }
    char digits[18];
    int decpt;
    int sigfigs = prec + 1;
    if (sigfigs > 17) sigfigs = 17;
    dtoa_digits(ax, sigfigs, digits, &decpt);
    int exp_val = decpt - 1;
    put_char(sk, digits[0]);
    if (prec > 0) {
        put_char(sk, '.');
        int idx = 1;
        for (int i = 0; i < prec; i++) put_char(sk, idx < sigfigs ? digits[idx++] : '0');
    }
    put_char(sk, 'e');
    put_char(sk, exp_val < 0 ? '-' : '+');
    int ae = exp_val < 0 ? -exp_val : exp_val;
    char ebuf[8];
    int en = u64_to_dec((uint64_t)ae, ebuf);
    reverse(ebuf, en);
    if (en < 2) put_char(sk, '0');
    put_str(sk, ebuf, (size_t)en);
}

enum len_mod { LEN_NONE, LEN_L, LEN_LL, LEN_Z, LEN_H, LEN_HH };

int vsnprintf(char *restrict buf, size_t size, const char *restrict fmt, va_list ap) {
    sink_t sk = { buf, size, 0 };
    for (const char *p = fmt; *p; p++) {
        if (*p != '%') { put_char(&sk, *p); continue; }
        p++;
        if (*p == '\0') break;
        int zero_pad = 0;
        while (*p == '0') { zero_pad = 1; p++; }
        int width = 0;
        while (*p >= '0' && *p <= '9') { width = width * 10 + (*p - '0'); p++; }
        int has_prec = 0, prec = 0;
        if (*p == '.') {
            p++;
            has_prec = 1;
            if (*p == '*') { prec = va_arg(ap, int); p++; }
            else { while (*p >= '0' && *p <= '9') { prec = prec * 10 + (*p - '0'); p++; } }
        }
        enum len_mod lm = LEN_NONE;
        if (*p == 'l') { p++; if (*p == 'l') { lm = LEN_LL; p++; } else lm = LEN_L; }
        else if (*p == 'z') { lm = LEN_Z; p++; }
        else if (*p == 'h') { p++; if (*p == 'h') { lm = LEN_HH; p++; } else lm = LEN_H; }

        switch (*p) {
        case 'd':
        case 'i': {
            int64_t v = (lm == LEN_LL) ? va_arg(ap, long long)
                      : (lm == LEN_L) ? va_arg(ap, long)
                      : va_arg(ap, int);
            emit_int(&sk, v, width, zero_pad);
            break;
        }
        case 'u': {
            uint64_t v = (lm == LEN_LL) ? va_arg(ap, unsigned long long)
                       : (lm == LEN_L) ? va_arg(ap, unsigned long)
                       : (lm == LEN_Z) ? (uint64_t)va_arg(ap, size_t)
                       : va_arg(ap, unsigned int);
            emit_uint(&sk, v, 10, width, zero_pad);
            break;
        }
        case 'x':
        case 'X': {
            uint64_t v = (lm == LEN_LL) ? va_arg(ap, unsigned long long)
                       : (lm == LEN_L) ? va_arg(ap, unsigned long)
                       : (lm == LEN_Z) ? (uint64_t)va_arg(ap, size_t)
                       : va_arg(ap, unsigned int);
            emit_uint(&sk, v, 16, width, zero_pad);
            break;
        }
        case 'p': {
            void *v = va_arg(ap, void *);
            put_str(&sk, "0x", 2);
            emit_uint(&sk, (uint64_t)(uintptr_t)v, 16, 0, 0);
            break;
        }
        case 's': {
            const char *s = va_arg(ap, const char *);
            size_t n = strlen(s);
            if (has_prec && (size_t)prec < n) n = (size_t)prec;
            put_padded(&sk, s, n, width, 0);
            break;
        }
        case 'c': {
            char c = (char)va_arg(ap, int);
            put_char(&sk, c);
            break;
        }
        case 'g':
        case 'G': {
            double v = va_arg(ap, double);
            emit_g(&sk, v, has_prec ? prec : 6);
            break;
        }
        case 'f':
        case 'F': {
            double v = va_arg(ap, double);
            emit_f(&sk, v, has_prec ? prec : -1);
            break;
        }
        case 'e':
        case 'E': {
            double v = va_arg(ap, double);
            emit_e(&sk, v, has_prec ? prec : -1);
            break;
        }
        case '%':
            put_char(&sk, '%');
            break;
        default:
            put_char(&sk, '%');
            put_char(&sk, *p);
            break;
        }
    }
    if (size > 0) {
        size_t term = sk.pos < size ? sk.pos : size - 1;
        buf[term] = '\0';
    }
    return (int)sk.pos;
}

int snprintf(char *restrict buf, size_t size, const char *restrict fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int r = vsnprintf(buf, size, fmt, ap);
    va_end(ap);
    return r;
}
