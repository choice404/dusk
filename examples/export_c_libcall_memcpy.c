#include <stdint.h>

/* The byte copy and the count behind the program's own memcpy. The loop writes
   through a volatile pointer, so no compiler turns it back into a memcpy call. */
static int64_t memcpy_copies_of_300;

/* Copies n bytes from src to dst, counting each copy of exactly 300 bytes. */
void memcpy_fixture_copy(char *dst, const char *src, int64_t n) {
    volatile char *out = dst;
    for (int64_t i = 0; i < n; i++) {
        out[i] = src[i];
    }
    if (n == 300) {
        __atomic_fetch_add(&memcpy_copies_of_300, 1, __ATOMIC_RELAXED);
    }
}

/* How many 300 byte copies went through the program's memcpy. */
int64_t memcpy_fixture_count(void) {
    return __atomic_load_n(&memcpy_copies_of_300, __ATOMIC_RELAXED);
}
