#include <stdint.h>

/* Calls on_event, a name the dusk files give a plain function, but spells it only
   through a token paste, so no line of this file holds the name whole. The build
   sees the call only in the compiled object, the way it sees a call from a
   prebuilt object or an archive. */
#define JOIN(a, b) a##b

int64_t JOIN(on_, event)(int64_t x);

int64_t c_fire(int64_t x) {
    return JOIN(on_, event)(x) + 1;
}
