// The library's own C source, which reaches the prebuilt object and never spells
// on_event itself.
#include <stdint.h>

int64_t obj_fire(int64_t x);

int64_t c_fire(int64_t x) {
    return obj_fire(x);
}
