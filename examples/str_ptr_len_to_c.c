/* The C side of str_ptr_len_to_c.dusk: a function taking a byte pointer and a count,
   the way a string crosses to C when it carries no NUL promise, which writes exactly
   those bytes between brackets. */
#include <stdint.h>
#include <stdio.h>

void c_write(const char *p, int64_t n) {
    fputc('[', stdout);
    if (n > 0) {
        fwrite(p, 1, (size_t)n, stdout);
    }
    fputs("]\n", stdout);
    fflush(stdout);
}
