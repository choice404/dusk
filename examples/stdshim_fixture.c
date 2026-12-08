#include <stdint.h>
#include <string.h>

/* The runtime's byte copy std.io and std.bufio declare. */
void cool_mem_copy(void *dst, const void *src, int64_t n);

/* Copies ten digits two bytes on over themselves and, in a second buffer, two bytes
   back, and writes both results into out, which holds 22 bytes: the forward copy, a
   space, the backward copy, and a NUL. */
void stdshim_overlap(char *out) {
    char ahead[11] = "0123456789";
    char back[11] = "0123456789";
    cool_mem_copy(ahead + 2, ahead, 6);
    cool_mem_copy(back, back + 2, 6);
    memcpy(out, ahead, 10);
    out[10] = ' ';
    memcpy(out + 11, back, 10);
    out[21] = 0;
}

/* A count of 0 and of -1 beside two null pointers, which copy nothing. Answers 1
   once both calls return. */
int64_t stdshim_empty(void) {
    cool_mem_copy(NULL, NULL, 0);
    cool_mem_copy(NULL, NULL, -1);
    return 1;
}

/* A positive count into a null pointer, the null fault. */
void stdshim_null_copy(void) {
    char src[4] = "abc";
    cool_mem_copy(NULL, src, 4);
}
