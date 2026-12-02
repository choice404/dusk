/* The C side of cptr_owned_ok.dusk: strlen of a C string cptr handed over, and the
   address it holds, so the dusk side can see no copy was made. */
#include <stdint.h>
#include <string.h>

int64_t c_strlen(const char *p) {
    return (int64_t)strlen(p);
}

int64_t c_same(const char *a, const char *b) {
    return a == b;
}
