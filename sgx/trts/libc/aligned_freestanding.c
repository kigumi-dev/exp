#include <stddef.h>
#include <stdint.h>
#include "libc.h"

/* ENCLU wants 128/512-byte aligned operands; malloc only gives 16. The original pointer sits
   just below the aligned block so sgx_aligned_free can find it. */
void *sgx_aligned_alloc(size_t align, size_t size)
{
    uint8_t *raw = malloc(size + align + sizeof(void *));
    if (!raw)
        return 0;
    uintptr_t start = (uintptr_t)raw + sizeof(void *);
    uintptr_t aligned = (start + align - 1) & ~(uintptr_t)(align - 1);
    ((void **)aligned)[-1] = raw;
    return (void *)aligned;
}

void sgx_aligned_free(void *p)
{
    if (p)
        free(((void **)p)[-1]);
}
