/* The C side of cptr_zero_string_not_null.dusk: a C function that trusts its
   argument to be a C string, as strlen does, and reports whether it was null. */
#include <stdint.h>
#include <string.h>

int64_t c_is_null(const char *p) {
    return p == 0;
}

int64_t c_strlen0(const char *p) {
    return (int64_t)strlen(p);
}
