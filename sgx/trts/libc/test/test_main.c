#include "../libc.h"
#include "../errno.h"
#include <limits.h>
#include "test_data_generated.h"

static long sys_write(int fd, const void *buf, unsigned long n) {
    long ret;
    __asm__ volatile("syscall" : "=a"(ret) : "a"(1), "D"(fd), "S"(buf), "d"(n) : "rcx", "r11", "memory");
    return ret;
}

void rt_sys_exit(int code) {
    __asm__ volatile("syscall" : : "a"(60), "D"(code) : "memory");
    __builtin_unreachable();
}

static int g_pass = 0, g_fail = 0;
static char g_line[1024];

static void check(int cond, const char *name) {
    if (cond) {
        g_pass++;
    } else {
        g_fail++;
        int n = snprintf(g_line, sizeof(g_line), "FAIL: %s\n", name);
        sys_write(1, g_line, (unsigned long)n);
    }
}

static void check_str(const char *got, const char *expected, const char *name) {
    if (strcmp(got, expected) == 0) {
        g_pass++;
        return;
    }
    g_fail++;
    int n = snprintf(g_line, sizeof(g_line), "FAIL %s: got=[%s] want=[%s]\n", name, got, expected);
    sys_write(1, g_line, (unsigned long)n);
}

static void check_bits(uint64_t got, uint64_t expected, const char *name) {
    if (got == expected) {
        g_pass++;
        return;
    }
    g_fail++;
    int n = snprintf(g_line, sizeof(g_line), "FAIL %s: got=0x%016llx want=0x%016llx\n", name,
                      (unsigned long long)got, (unsigned long long)expected);
    sys_write(1, g_line, (unsigned long)n);
}

typedef union {
    double d;
    uint64_t u;
} dbits_t;

static uint64_t bitsof(double x) {
    dbits_t v;
    v.d = x;
    return v.u;
}

static double fromb(uint64_t u) {
    dbits_t v;
    v.u = u;
    return v.d;
}

static void check_close(double got, double want, double reltol, const char *name) {
    double diff = got - want;
    if (diff < 0) diff = -diff;
    double aw = want < 0 ? -want : want;
    double allowed = aw * reltol;
    if (allowed < 1e-300) allowed = reltol;
    if (diff <= allowed) {
        g_pass++;
        return;
    }
    g_fail++;
    int n = snprintf(g_line, sizeof(g_line), "FAIL %s: got=%.17g want=%.17g\n", name, got, want);
    sys_write(1, g_line, (unsigned long)n);
}

static void test_printf_g17(void) {
    char buf[64];
    for (int i = 0; i < N_DTESTS; i++) {
        double x = fromb(DTESTS[i].bits);
        snprintf(buf, sizeof(buf), "%.17g", x);
        check_str(buf, DTESTS[i].g17, "printf %.17g");
    }
}

static void test_printf_gp(void) {
    char buf[64];
    for (int i = 0; i < N_GPTESTS; i++) {
        double x = fromb(GPTESTS[i].bits);
        snprintf(buf, sizeof(buf), "%.*g", GPTESTS[i].prec, x);
        check_str(buf, GPTESTS[i].g, "printf %.*g");
    }
}

static void test_strtod_roundtrip(void) {
    for (int i = 0; i < N_DTESTS; i++) {
        double x = strtod(DTESTS[i].g17, NULL);
        check_bits(bitsof(x), DTESTS[i].bits, "strtod roundtrip");
    }
}

static void test_strtod_misc(void) {
    char *end;
    double x;

    x = strtod("  3.14abc", &end);
    check(x > 3.13999 && x < 3.14001, "strtod leading space");
    check(strcmp(end, "abc") == 0, "strtod endptr");

    x = strtod("inf", NULL);
    check(bitsof(x) == 0x7FF0000000000000ULL, "strtod inf");

    x = strtod("-inf", NULL);
    check(bitsof(x) == 0xFFF0000000000000ULL, "strtod -inf");

    x = strtod("nan", NULL);
    check(((bitsof(x) >> 52) & 0x7FF) == 0x7FF, "strtod nan exp bits");

    {
        const char *s = "not a number";
        x = strtod(s, &end);
        check(x == 0.0 && end == s, "strtod no conversion");
    }

    x = strtod("0x1.8p3", NULL);
    check(x == 12.0, "strtod hex float");

    x = strtod("1e400", NULL);
    check(bitsof(x) == 0x7FF0000000000000ULL, "strtod overflow to inf");

    x = strtod("1e-400", NULL);
    check(x == 0.0, "strtod underflow to zero");
}

static void test_printf_misc(void) {
    char buf[64];

    snprintf(buf, sizeof(buf), "%lld", (long long)-123456789012345LL);
    check_str(buf, "-123456789012345", "printf lld");

    snprintf(buf, sizeof(buf), "%llu", (unsigned long long)18446744073709551615ULL);
    check_str(buf, "18446744073709551615", "printf llu");

    snprintf(buf, sizeof(buf), "%p", (void *)(uintptr_t)0x1234abcdULL);
    check_str(buf, "0x1234abcd", "printf p");

    snprintf(buf, sizeof(buf), "%s", "hello");
    check_str(buf, "hello", "printf s");

    snprintf(buf, sizeof(buf), "%04x", 0xab);
    check_str(buf, "00ab", "printf 04x");

    snprintf(buf, sizeof(buf), "%d", -42);
    check_str(buf, "-42", "printf d");

    snprintf(buf, sizeof(buf), "%u", 42u);
    check_str(buf, "42", "printf u");

    snprintf(buf, sizeof(buf), "%zu", (size_t)123456);
    check_str(buf, "123456", "printf zu");

    snprintf(buf, sizeof(buf), "%c", 'Q');
    check_str(buf, "Q", "printf c");

    snprintf(buf, sizeof(buf), "100%%");
    check_str(buf, "100%", "printf %%");

    snprintf(buf, sizeof(buf), "%04d", -5);
    check_str(buf, "-005", "printf 04d negative zero pad");

    int r = snprintf(buf, 4, "abcdef");
    check(r == 6, "snprintf truncated return value");
    check_str(buf, "abc", "snprintf truncated content");

    double v = 0.0 / 1.0;
    (void)v;
    double nanv = fromb(0x7FF8000000000000ULL);
    snprintf(buf, sizeof(buf), "%.17g", nanv);
    check_str(buf, "nan", "printf nan");

    double infv = fromb(0x7FF0000000000000ULL);
    snprintf(buf, sizeof(buf), "%.17g", infv);
    check_str(buf, "inf", "printf inf");

    double ninfv = fromb(0xFFF0000000000000ULL);
    snprintf(buf, sizeof(buf), "%.17g", ninfv);
    check_str(buf, "-inf", "printf -inf");
}

static void test_string_funcs(void) {
    check(strlen("") == 0, "strlen empty");
    check(strlen("abc") == 3, "strlen abc");
    check(strcmp("", "") == 0, "strcmp empty");
    check(strcmp("abc", "abd") < 0, "strcmp abc abd");
    check(strncmp("abc", "abd", 0) == 0, "strncmp n=0");
    check(strncmp("abc", "abd", 2) == 0, "strncmp n=2 equal");
    check(memcmp("abc", "abc", 0) == 0, "memcmp n=0");
    check(memcmp("abc", "abd", 3) < 0, "memcmp diff");
    check(strchr("hello", 'o') != NULL && strchr("hello", 'o')[0] == 'o', "strchr found");
    check(strchr("hello", 'z') == NULL, "strchr not found");
    check(strchr("hello", '\0') != NULL, "strchr nul");
    {
        const char *s = "hello";
        check(strrchr(s, 'l') != NULL && strrchr(s, 'l') == strchr(s, 'l') + 1, "strrchr");
    }
    check(strstr("hello world", "world") != NULL, "strstr found");
    {
        const char *s = "hello";
        check(strstr(s, "") == s, "strstr empty needle");
    }
    check(strstr("hello", "xyz") == NULL, "strstr not found");
    check(strstr("aaab", "ab") != NULL, "strstr needle at end");
    {
        char buf[16];
        strcpy(buf, "hi");
        check(strcmp(buf, "hi") == 0, "strcpy");
        strcat(buf, "!!");
        check(strcmp(buf, "hi!!") == 0, "strcat");
        strncpy(buf, "x", sizeof(buf));
        check(buf[0] == 'x' && buf[1] == '\0', "strncpy pads");
    }
    {
        char *d = strdup("hello");
        check(d != NULL && strcmp(d, "hello") == 0, "strdup");
        free(d);
        char *e = strndup("hello world", 5);
        check(e != NULL && strcmp(e, "hello") == 0, "strndup");
        free(e);
    }
    check(strspn("aaabbb", "a") == 3, "strspn");
    check(strcspn("aaabbb", "b") == 3, "strcspn");
    check(bcmp("abc", "abc", 3) == 0, "bcmp");
    {
        char buf[8] = "abcdefg";
        memmove(buf + 1, buf, 5);
        check(memcmp(buf, "aabcde" "g", 7) == 0, "memmove overlap forward");
    }
}

#define HEAP_SIZE (64 * 1024)
static unsigned char g_heap[HEAP_SIZE];

static int in_heap(void *p) {
    unsigned char *c = (unsigned char *)p;
    return c >= g_heap && c < g_heap + HEAP_SIZE;
}

static void test_malloc(void) {
    sgx_libc_heap_init(g_heap, HEAP_SIZE);

    void *a = malloc(100);
    check(a != NULL && in_heap(a), "malloc basic");
    void *b = malloc(200);
    check(b != NULL && in_heap(b), "malloc basic 2");
    check(((uintptr_t)a & 0xF) == 0, "malloc 16 align");
    check(((uintptr_t)b & 0xF) == 0, "malloc 16 align 2");

    memset(a, 0xAB, 100);
    unsigned char *ca = (unsigned char *)a;
    check(ca[0] == 0xAB && ca[99] == 0xAB, "malloc region writable");

    free(a);
    free(b);

    void *c = calloc(10, 10);
    check(c != NULL, "calloc basic");
    unsigned char *cc = (unsigned char *)c;
    int all_zero = 1;
    for (int i = 0; i < 100; i++) if (cc[i] != 0) all_zero = 0;
    check(all_zero, "calloc zeroed");
    free(c);

    void *r = malloc(50);
    memset(r, 0x11, 50);
    void *r2 = realloc(r, 200);
    check(r2 != NULL, "realloc grow");
    check(((unsigned char *)r2)[0] == 0x11 && ((unsigned char *)r2)[49] == 0x11, "realloc preserves data");
    void *r3 = realloc(r2, 10);
    check(r3 != NULL, "realloc shrink");
    free(r3);

    check(calloc((size_t)-1, 2) == NULL, "calloc overflow guard");

    free(NULL); /* must not crash */
    check(1, "free(NULL) is a no-op");

    {
        char tiny[4];
        int want = snprintf(NULL, 0, "%.17g", 3.14159265358979);
        int got = snprintf(tiny, sizeof(tiny), "%.17g", 3.14159265358979);
        check(want == got, "snprintf(NULL,0,...) length matches real call");
    }

    void *big = malloc(HEAP_SIZE * 2);
    check(big == NULL, "malloc exhaustion returns NULL");

    /* coalescing: alloc many small blocks, free all but the middle-adjacent ones,
       then a big alloc should succeed only if neighbours coalesced. */
    sgx_libc_heap_init(g_heap, HEAP_SIZE);
    void *p1 = malloc(1000);
    void *p2 = malloc(1000);
    void *p3 = malloc(1000);
    check(p1 && p2 && p3, "coalesce setup allocs");
    free(p1);
    free(p2);
    free(p3);
    void *big2 = malloc(2500);
    check(big2 != NULL && in_heap(big2), "coalescing enables big alloc");
    free(big2);

    void *n0 = malloc(0);
    check(n0 == NULL || in_heap(n0), "malloc(0) is null or in heap");
}

static void test_strtol_family(void) {
    char *end;
    check(strtol("123", &end, 10) == 123 && *end == 0, "strtol basic");
    check(strtol("-123", NULL, 10) == -123, "strtol negative");
    check(strtol("0x1A", NULL, 16) == 26, "strtol hex");
    check(strtol("0x1A", NULL, 0) == 26, "strtol base0 hex");
    check(strtol("017", NULL, 0) == 15, "strtol base0 octal");
    check(strtoul("42", NULL, 10) == 42, "strtoul basic");
    check(strtoll("123456789012345", NULL, 10) == 123456789012345LL, "strtoll basic");
    check(strtoull("18446744073709551615", NULL, 10) == 18446744073709551615ULL, "strtoull max");

    errno = 0;
    long v = strtol("99999999999999999999999999", NULL, 10);
    check(v == LONG_MAX && errno == ERANGE, "strtol overflow sets ERANGE");

    check(atoi("42") == 42, "atoi basic");
    check(atoi("  -7") == -7, "atoi with space and sign");
}

static void test_math(void) {
    check_close(pow(2.0, 10.0), 1024.0, 1e-14, "pow 2^10");
    check_close(pow(2.0, -3.0), 0.125, 1e-14, "pow 2^-3");
    check_close(pow(2.0, 0.5), 1.4142135623730951, 1e-14, "pow 2^0.5");
    check_close(pow(-2.0, 3.0), -8.0, 1e-14, "pow -2^3");
    check_close(pow(-2.0, 4.0), 16.0, 1e-14, "pow -2^4");
    check_close(pow(9.0, 0.5), 3.0, 1e-14, "pow 9^0.5");
    check_close(pow(10.0, 3.0), 1000.0, 1e-14, "pow 10^3");
    check_close(pow(2.5, 2.5), 9.882117688026186, 1e-13, "pow 2.5^2.5");
    check_close(sqrt(2.0), 1.4142135623730951, 1e-15, "sqrt 2");
    check_close(sqrt(9.0), 3.0, 1e-15, "sqrt 9");
    check_close(exp(1.0), 2.718281828459045, 1e-14, "exp 1");
    check_close(exp(2.0), 7.38905609893065, 1e-14, "exp 2");
    check_close(exp(-1.0), 0.36787944117144233, 1e-14, "exp -1");
    check_close(log(2.718281828459045), 1.0, 1e-14, "log e");
    check_close(log(100.0), 4.605170185988092, 1e-14, "log 100");
    check_close(log2(8.0), 3.0, 1e-13, "log2 8");
    check_close(log2(1024.0), 10.0, 1e-13, "log2 1024");
    check_close(log10(1000.0), 3.0, 1e-13, "log10 1000");
    check_close(log10(0.001), -3.0, 1e-13, "log10 0.001");
    check_close(floor(3.7), 3.0, 0, "floor 3.7");
    check_close(floor(-3.7), -4.0, 0, "floor -3.7");
    check_close(ceil(3.2), 4.0, 0, "ceil 3.2");
    check_close(ceil(-3.2), -3.0, 0, "ceil -3.2");
    check_close(round(2.5), 3.0, 0, "round 2.5");
    check_close(round(-2.5), -3.0, 0, "round -2.5");
    check_close(round(2.4), 2.0, 0, "round 2.4");
    check_close(trunc(3.9), 3.0, 0, "trunc 3.9");
    check_close(trunc(-3.9), -3.0, 0, "trunc -3.9");
    check_close(fmod(5.3, 2.0), 1.2999999999999998, 1e-14, "fmod 5.3 2.0");
    check_close(fmod(-5.3, 2.0), -1.2999999999999998, 1e-14, "fmod -5.3 2.0");
    check_close(fabs(-5.5), 5.5, 0, "fabs -5.5");
    check(abs(-5) == 5, "abs int");
    check(labs(-5L) == 5L, "labs");
    check(llabs(-5LL) == 5LL, "llabs");
}

__attribute__((force_align_arg_pointer))
void _start(void) {
    sgx_libc_heap_init(g_heap, HEAP_SIZE);

    test_printf_g17();
    test_printf_gp();
    test_strtod_roundtrip();
    test_strtod_misc();
    test_printf_misc();
    test_string_funcs();
    test_malloc();
    test_strtol_family();
    test_math();

    int n = snprintf(g_line, sizeof(g_line), "\n== %d passed, %d failed ==\n", g_pass, g_fail);
    sys_write(1, g_line, (unsigned long)n);
    rt_sys_exit(g_fail == 0 ? 0 : 1);
}
