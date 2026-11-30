/* Misuses of the runtime's length carrying entries, one per name, each of which
   must abort with its named sentence. examples/runtime_n_faults.dusk compiles
   this file in and runs the misuse its first argument names, so a record pins
   the whole stderr of each in the build the record names. */

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

void cool_cptr_check(const char *p, int64_t n, const char *loc);
void cool_cbuf_check(const char *p, int64_t n, const char *loc);
int64_t cool_str_eq_n(const char *a, int64_t la, const char *b, int64_t lb);
char *cool_str_copy(const char *p, int64_t n);
int64_t cool_loop_init(void);
void *cool_future_new(int64_t elem_size);
int64_t cool_future_gen(void *f);
int64_t cool_future_try_w(void *f, int64_t gen, void *out, void *err_out, int64_t width);
void *cool_argv_strings(int32_t argc, char **argv);
void cool_gen_free_at(void *p, const char *loc);

static const char *LOC = "tests/runtime/rt_n_faults.c";

/* A view of n bytes with nothing after them */
static char *view_of(const char *s, size_t n) {
    char *v = malloc(n);
    if (!v) {
        abort();
    }
    memcpy(v, s, n);
    return v;
}

/* Runs the misuse name names; answers 0 when it returned, which no case should,
   and 2 for a name no case takes */
int64_t rt_n_fault(const char *name) {
    if (strcmp(name, "cptr_nul_at") == 0) {
        cool_cptr_check(view_of("ab\0cd", 5), 5, LOC);
    } else if (strcmp(name, "cptr_nul") == 0) {
        cool_cptr_check(view_of("\0", 1), 1, NULL);
    } else if (strcmp(name, "cbuf_nul_at") == 0) {
        cool_cbuf_check(view_of("abcd\0", 5), 5, LOC);
    } else if (strcmp(name, "cbuf_nul") == 0) {
        cool_cbuf_check(view_of("a\0b", 3), 3, NULL);
    } else if (strcmp(name, "null_span") == 0) {
        cool_str_eq_n(NULL, 3, "abc", 3);
    } else if (strcmp(name, "copy_negative") == 0) {
        cool_str_copy("abc", -1);
    } else if (strcmp(name, "width_12") == 0) {
        cool_loop_init();
        void *f = cool_future_new(8);
        int64_t got = 0;
        unsigned char slot[16];
        cool_future_try_w(f, cool_future_gen(f), &got, slot, 12);
    } else if (strcmp(name, "free_argv_pairs") == 0) {
        char *args[1] = { "x" };
        cool_gen_free_at(cool_argv_strings(1, args), LOC);
    } else {
        return 2;
    }
    return 0;
}
