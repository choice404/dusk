#include <stdint.h>
#include <stdlib.h>

/* The C view of a dusk string held in a struct a raw pointer hands over */
struct dusk_string {
    const char *p;
    int64_t n;
};

/* The C view of the dusk struct Holder { id: int64, s: string } */
struct holder {
    int64_t id;
    struct dusk_string s;
};

static const char letters[] = "abcdefXYZ";

/* Fills the holder's string with a view of three bytes, bcd, with more letters
 * after them and no NUL until the end of the array */
void *view_holder(int64_t n) {
    struct holder *h = calloc(1, (size_t)n);
    h->id = 1;
    h->s.p = letters + 1;
    h->s.n = 3;
    return h;
}

void holder_free(void *p) {
    free(p);
}
