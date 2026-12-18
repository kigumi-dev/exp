typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef unsigned long long u64;
typedef unsigned long usize;

struct tdx_module_args {
    u64 rcx;
    u64 rdx;
    u64 r8;
    u64 r9;
    u64 r10;
    u64 r11;
    u64 r12;
    u64 r13;
    u64 r14;
    u64 r15;
    u64 rbx;
    u64 rdi;
    u64 rsi;
};

extern u64 kg_tdx_tdcall(u64 leaf, struct tdx_module_args *args);
extern void *memset(void *dst, int c, usize n);
extern void *memcpy(void *dst, const void *src, usize n);
extern int memcmp(const void *a, const void *b, usize n);

static u64 tdx_cc_mask;
static u32 tdx_gpa_width;
static u8 tdx_quote_buf[128 * 1024] __attribute__((aligned(4096)));
static u32 tdx_quote_len;

static void cpuid_count(u32 leaf, u32 subleaf, u32 *eax, u32 *ebx, u32 *ecx, u32 *edx)
{
    __asm__ volatile("cpuid"
                     : "=a"(*eax), "=b"(*ebx), "=c"(*ecx), "=d"(*edx)
                     : "a"(leaf), "c"(subleaf));
}

int kg_tdx_probe(void)
{
    u32 eax, ebx, ecx, edx;
    char sig[12];
    cpuid_count(0x21, 0, &eax, &ebx, &ecx, &edx);
    memcpy(sig, &ebx, 4);
    memcpy(sig + 4, &edx, 4);
    memcpy(sig + 8, &ecx, 4);
    return memcmp(sig, "IntelTDX    ", 12) == 0;
}

static int tdx_vp_info(void)
{
    struct tdx_module_args args;
    memset(&args, 0, sizeof(args));
    if (kg_tdx_tdcall(1, &args) != 0)
        return 1;
    tdx_gpa_width = (u32)(args.rcx & 0x3f);
    if (tdx_gpa_width == 0 || tdx_gpa_width > 63)
        return 1;
    tdx_cc_mask = 1ULL << (tdx_gpa_width - 1);
    return 0;
}

int kg_tdx_report(const u8 *reportdata, u8 *tdreport)
{
    struct tdx_module_args args;
    if (tdx_gpa_width == 0 && tdx_vp_info() != 0)
        return 1;
    memset(&args, 0, sizeof(args));
    args.rcx = (u64)tdreport;
    args.rdx = (u64)reportdata;
    args.r8 = 0;
    return kg_tdx_tdcall(4, &args) == 0 ? 0 : 1;
}

int kg_tdx_extend_rtmr(u32 index, const u8 *data)
{
    struct tdx_module_args args;
    if (tdx_gpa_width == 0 && tdx_vp_info() != 0)
        return 1;
    memset(&args, 0, sizeof(args));
    args.rcx = (u64)data;
    args.rdx = index;
    return kg_tdx_tdcall(2, &args) == 0 ? 0 : 1;
}

int kg_tdx_quote(const u8 *reportdata, u8 *out, usize cap)
{
    struct tdx_module_args args;
    u64 quote_gpa;
    u32 out_len;
    if (tdx_gpa_width == 0 && tdx_vp_info() != 0)
        return 1;
    memset(tdx_quote_buf, 0, sizeof(tdx_quote_buf));
    *(u64 *)(tdx_quote_buf + 0) = 1;
    *(u32 *)(tdx_quote_buf + 16) = 1024;
    if (kg_tdx_report(reportdata, tdx_quote_buf + 24) != 0)
        return 1;
    quote_gpa = ((u64)tdx_quote_buf) | tdx_cc_mask;
    memset(&args, 0, sizeof(args));
    args.rcx = 0xFFCC;
    args.r10 = 0;
    args.r11 = 0x10002;
    args.r12 = quote_gpa;
    args.r13 = sizeof(tdx_quote_buf);
    if (kg_tdx_tdcall(0, &args) != 0 || args.r10 != 0)
        return 1;
    for (volatile u32 spin = 0; spin < 100000000; spin++) {
        if (*(volatile u64 *)(tdx_quote_buf + 8) != 0xffffffffffffffffULL)
            break;
        __asm__ volatile("pause");
    }
    if (*(u64 *)(tdx_quote_buf + 8) != 0)
        return 1;
    out_len = *(u32 *)(tdx_quote_buf + 20);
    if (out_len == 0 || out_len > sizeof(tdx_quote_buf) - 24 || out_len > cap)
        return 1;
    memcpy(out, tdx_quote_buf + 24, out_len);
    tdx_quote_len = out_len;
    return 0;
}

u32 kg_tdx_quote_len(void)
{
    return tdx_quote_len;
}
