/* A bump allocator that stands under the whole process: malloc, free, calloc, and
   realloc defined together, as the C library asks of a replacement, so the runtime's
   allocations and the C library's own reach it. Each block keeps its size in the word
   before it so realloc can copy, and free gives nothing back. */
#include <stddef.h>
#include <string.h>
#include <sys/mman.h>

#define BUMP_CAP ((size_t)256 << 20)
#define BUMP_HEAD 16

static char *bump_arena;
static size_t bump_used;
static long bump_served;

/* How many blocks the allocator has handed out */
long bump_count(void) {
    return __atomic_load_n(&bump_served, __ATOMIC_SEQ_CST);
}

/* Maps the arena on the first call; a race maps twice and keeps one */
static char *bump_base(void) {
    char *base = __atomic_load_n(&bump_arena, __ATOMIC_SEQ_CST);
    if (base != NULL) {
        return base;
    }
    void *p = mmap(NULL, BUMP_CAP, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (p == MAP_FAILED) {
        return NULL;
    }
    char *expected = NULL;
    if (!__atomic_compare_exchange_n(&bump_arena, &expected, (char *)p, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) {
        munmap(p, BUMP_CAP);
        return expected;
    }
    return p;
}

void *malloc(size_t n) {
    char *base = bump_base();
    if (base == NULL || n > BUMP_CAP) {
        return NULL;
    }
    size_t need = (n + BUMP_HEAD + 15) & ~(size_t)15;
    size_t at = __atomic_fetch_add(&bump_used, need, __ATOMIC_SEQ_CST);
    if (at + need > BUMP_CAP) {
        return NULL;
    }
    __atomic_fetch_add(&bump_served, 1, __ATOMIC_SEQ_CST);
    *(size_t *)(base + at) = n;
    return base + at + BUMP_HEAD;
}

void free(void *p) {
    (void)p;
}

void *calloc(size_t count, size_t size) {
    if (size != 0 && count > (size_t)-1 / size) {
        return NULL;
    }
    void *p = malloc(count * size);
    if (p != NULL) {
        memset(p, 0, count * size);
    }
    return p;
}

void *realloc(void *p, size_t n) {
    void *q = malloc(n);
    if (p == NULL || q == NULL) {
        return q;
    }
    size_t old = *(size_t *)((char *)p - BUMP_HEAD);
    memcpy(q, p, old < n ? old : n);
    return q;
}
