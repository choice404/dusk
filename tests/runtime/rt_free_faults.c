/* Addresses the language's free must refuse by name, minted in C because no dusk
   expression names them: a misaligned address inside a collected block, and a
   static argv string. Each dusk program that compiles this file in frees one of
   them itself, so its fault names the program's own line, in every build. */

#include <stdint.h>

void *cool_collect_alloc(int64_t size);
void *cool_argv_strings(int32_t argc, char **argv);

/* Three bytes into a fresh collected block */
char *rt_collected_interior(void) {
    char *p = cool_collect_alloc(64);
    return p + 3;
}

/* The one string of an argv block minted for a single argument */
const char *rt_static_string(void) {
    static char arg[] = "static";
    char *args[1] = { arg };
    struct {
        const char *p;
        int64_t n;
    } *v = cool_argv_strings(1, args);
    return v[0].p;
}
