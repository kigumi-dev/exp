#include "libc.h"

typedef struct block_header {
    size_t size;
    int is_free;
    struct block_header *prev;
    struct block_header *next;
} block_header_t;

#define HEADER_SIZE (sizeof(block_header_t))
#define MIN_SPLIT_PAYLOAD 16

static unsigned char *g_heap_base;
static unsigned char *g_heap_end;
static block_header_t *g_first;

static size_t align16(size_t n) {
    return (n + 15) & ~(size_t)15;
}

void sgx_libc_heap_init(void *base, size_t size) {
    uintptr_t b = (uintptr_t)base;
    uintptr_t aligned_b = (b + 15) & ~(uintptr_t)15;
    size_t shrink = (size_t)(aligned_b - b);
    if (shrink > size) {
        g_heap_base = NULL;
        g_heap_end = NULL;
        g_first = NULL;
        return;
    }
    size -= shrink;
    uintptr_t end = aligned_b + size;
    end &= ~(uintptr_t)15;
    if (end <= aligned_b || (size_t)(end - aligned_b) <= HEADER_SIZE) {
        g_heap_base = NULL;
        g_heap_end = NULL;
        g_first = NULL;
        return;
    }
    g_heap_base = (unsigned char *)aligned_b;
    g_heap_end = (unsigned char *)end;
    g_first = (block_header_t *)g_heap_base;
    g_first->size = (size_t)(end - aligned_b) - HEADER_SIZE;
    g_first->is_free = 1;
    g_first->prev = NULL;
    g_first->next = NULL;
}

static void split_block(block_header_t *block, size_t needed) {
    if (block->size < needed + HEADER_SIZE + MIN_SPLIT_PAYLOAD) return;
    unsigned char *rest_addr = (unsigned char *)block + HEADER_SIZE + needed;
    block_header_t *rest = (block_header_t *)rest_addr;
    rest->size = block->size - needed - HEADER_SIZE;
    rest->is_free = 1;
    rest->prev = block;
    rest->next = block->next;
    if (rest->next) rest->next->prev = rest;
    block->next = rest;
    block->size = needed;
}

void *malloc(size_t size) {
    if (!g_first) return NULL;
    size_t needed = align16(size);
    if (needed == 0) needed = 16;
    for (block_header_t *b = g_first; b; b = b->next) {
        if (b->is_free && b->size >= needed) {
            split_block(b, needed);
            b->is_free = 0;
            return (unsigned char *)b + HEADER_SIZE;
        }
    }
    return NULL;
}

void *calloc(size_t nmemb, size_t size) {
    if (nmemb != 0 && size > (size_t)-1 / nmemb) return NULL;
    size_t total = nmemb * size;
    void *p = malloc(total);
    if (p) memset(p, 0, total);
    return p;
}

static void coalesce(block_header_t *block) {
    if (block->next && block->next->is_free) {
        block_header_t *n = block->next;
        block->size += HEADER_SIZE + n->size;
        block->next = n->next;
        if (block->next) block->next->prev = block;
    }
    if (block->prev && block->prev->is_free) {
        block_header_t *p = block->prev;
        p->size += HEADER_SIZE + block->size;
        p->next = block->next;
        if (p->next) p->next->prev = p;
    }
}

void free(void *ptr) {
    if (!ptr) return;
    block_header_t *block = (block_header_t *)((unsigned char *)ptr - HEADER_SIZE);
    block->is_free = 1;
    coalesce(block);
}

void *realloc(void *ptr, size_t size) {
    if (!ptr) return malloc(size);
    if (size == 0) {
        free(ptr);
        return NULL;
    }
    block_header_t *block = (block_header_t *)((unsigned char *)ptr - HEADER_SIZE);
    size_t needed = align16(size);
    if (block->size >= needed) {
        split_block(block, needed);
        return ptr;
    }
    void *newp = malloc(size);
    if (!newp) return NULL;
    size_t copy = block->size < size ? block->size : size;
    memcpy(newp, ptr, copy);
    free(ptr);
    return newp;
}
