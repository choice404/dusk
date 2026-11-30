// Bare calls of three dusk functions named like the trial link's probe once named
// its own table and entry: none of them is C, so the library build refuses each.
#include <stdint.h>

int64_t _start(int64_t x);
int64_t dusk_trial_refs(int64_t x);
int64_t dusk_trial_entry(int64_t x);

int64_t c_go(int64_t x) {
    return _start(x) + dusk_trial_refs(x) + dusk_trial_entry(x);
}
