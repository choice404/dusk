#include <stdint.h>
#include <stdlib.h>

/* A zeroed block for a raw pointer to view: every field reads as zero, an
 * interface value's data and dispatch table pointers included */
void *zeroed_block(int64_t n) {
    return calloc(1, (size_t)n);
}
