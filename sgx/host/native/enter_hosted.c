/* EENTER through the kernel's vDSO. The user handler only records the registers the enclave
   left in EEXIT; the Kigumi side decides what to do and enters again. */
#include <elf.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <sys/auxv.h>

struct kg_sgx_regs {
    uint64_t rdi, rsi, rdx, r8, r9;
    int64_t ret;
    uint64_t exception_vector, exception_error, exception_addr;
};

struct sgx_enclave_run {
    uint64_t tcs;
    uint32_t function;
    uint16_t exception_vector;
    uint16_t exception_error_code;
    uint64_t exception_addr;
    uint64_t user_handler;
    uint64_t user_data;
    uint8_t reserved[216];
};

typedef int (*vdso_enter_t)(unsigned long rdi, unsigned long rsi, unsigned long rdx, unsigned int leaf,
                            unsigned long r8, unsigned long r9, struct sgx_enclave_run *run);

static void *lookup_vdso(void)
{
    const uint8_t *base = (const uint8_t *)getauxval(AT_SYSINFO_EHDR);
    if (!base)
        return 0;
    const Elf64_Ehdr *eh = (const Elf64_Ehdr *)base;
    const Elf64_Shdr *sh = (const Elf64_Shdr *)(base + eh->e_shoff);
    for (int i = 0; i < eh->e_shnum; i++) {
        if (sh[i].sh_type != SHT_DYNSYM)
            continue;
        const Elf64_Sym *syms = (const Elf64_Sym *)(base + sh[i].sh_offset);
        const char *names = (const char *)(base + sh[sh[i].sh_link].sh_offset);
        size_t n = sh[i].sh_size / sizeof(Elf64_Sym);
        for (size_t j = 0; j < n; j++)
            if (strcmp(names + syms[j].st_name, "__vdso_sgx_enter_enclave") == 0)
                return (void *)(base + syms[j].st_value);
    }
    return 0;
}

int kg_sgx_vdso_available(void)
{
    return lookup_vdso() != 0;
}

static int record_exit(long rdi, long rsi, long rdx, long rsp, long r8, long r9, struct sgx_enclave_run *run)
{
    struct kg_sgx_regs *io = (struct kg_sgx_regs *)run->user_data;
    (void)rsp;
    io->rdi = rdi;
    io->rsi = rsi;
    io->rdx = rdx;
    io->r8 = r8;
    io->r9 = r9;
    return 0;
}

int kg_sgx_enter(uint64_t tcs, struct kg_sgx_regs *io)
{
    vdso_enter_t enter = (vdso_enter_t)lookup_vdso();
    if (!enter)
        return -1;
    struct sgx_enclave_run run;
    memset(&run, 0, sizeof run);
    run.tcs = tcs;
    run.user_handler = (uint64_t)record_exit;
    run.user_data = (uint64_t)io;
    int ret = enter(io->rdi, io->rsi, io->rdx, 2, io->r8, io->r9, &run);
    io->ret = ret;
    io->exception_vector = run.exception_vector;
    io->exception_error = run.exception_error_code;
    io->exception_addr = run.exception_addr;
    return ret;
}

#include <sys/mman.h>

int64_t kg_sgx_addr(const void *p)
{
    return (int64_t)(uintptr_t)p;
}

/* Returns the mapped address or -1; keeps pointer/integer conversions out of Kigumi. */
int64_t kg_sgx_map(int64_t addr, size_t len, int prot, int flags, int fd)
{
    void *p = mmap((void *)(uintptr_t)addr, len, prot, flags, fd, 0);
    return p == MAP_FAILED ? -1 : (int64_t)(uintptr_t)p;
}

#include <fcntl.h>
#include <unistd.h>

/* Reads a whole file into a malloc'd buffer. Why not `fs.Files.readBytes`: it accumulates with
   `Bytes.concat`, which appends one byte at a time through the runtime's string-keyed dispatch,
   so a 6 MB SGXS takes minutes. */
static uint64_t g_slurp_len;

int64_t kg_sgx_slurp_len(void)
{
    return (int64_t)g_slurp_len;
}

uint8_t *kg_sgx_slurp(const char *path)
{
    g_slurp_len = 0;
    int fd = open(path, O_RDONLY);
    if (fd < 0)
        return 0;
    off_t size = lseek(fd, 0, SEEK_END);
    if (size < 0 || lseek(fd, 0, SEEK_SET) < 0) {
        close(fd);
        return 0;
    }
    uint8_t *buf = malloc((size_t)size ? (size_t)size : 1);
    if (!buf) {
        close(fd);
        return 0;
    }
    size_t got = 0;
    while (got < (size_t)size) {
        ssize_t n = read(fd, buf + got, (size_t)size - got);
        if (n <= 0) {
            free(buf);
            close(fd);
            return 0;
        }
        got += (size_t)n;
    }
    close(fd);
    g_slurp_len = got;
    return buf;
}
