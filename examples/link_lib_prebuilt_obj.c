// Compiled to target/testrun/link_lib_prebuilt_obj.o by the link_lib_prebuilt
// special and handed to a library build as a @link file: a prebuilt object whose
// call of on_event is a call by a name a dusk function of the library also takes.
#include <stdint.h>

int64_t on_event(int64_t x);

int64_t obj_fire(int64_t x) {
    return on_event(x);
}
