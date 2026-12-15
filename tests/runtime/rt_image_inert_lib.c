/* The library half of the inert image guard check: the runtime and this file are
   linked into one shared object, where the image guard's start bound is a symbol
   the link leaves undefined. A release from here must end the process by name at
   the image self test, before it reads a header anywhere. */

#include <stdint.h>
#include <string.h>

void *cool_gen_alloc(int64_t size);
void cool_release_str_at(void *p, const char *loc);

/* Releases one heap string; returns only if the release did not fault */
int rt_inert_release(void) {
    char *s = cool_gen_alloc(8);
    memcpy(s, "heap", 5);
    cool_release_str_at(s, "tests/runtime/rt_image_inert_lib.c");
    return 0;
}
