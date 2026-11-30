#include <stdint.h>

/* Calls lib_helper by its bare name, which only a dusk function of the library
   takes. */
int64_t lib_helper(int64_t x);

int64_t c_go(int64_t x) {
    return lib_helper(x);
}
