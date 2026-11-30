#include <stdint.h>
#include <stdlib.h>

/* A zeroed block for a raw pointer to view: every field reads as zero, a
 * function value's code pointer included */
void *zeroed_block(int64_t n) {
    return calloc(1, (size_t)n);
}
