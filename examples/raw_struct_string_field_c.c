#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

/* The C view of a dusk string held in a struct a raw pointer hands over: its data
 * pointer and its byte length, two words */
struct dusk_string {
    const char *p;
    int64_t n;
};

/* The C view of the dusk struct Rec { id: int64, name: string, tag: int64 } */
struct rec {
    int64_t id;
    struct dusk_string name;
    int64_t tag;
};

void *rec_block(int64_t n) {
    return calloc(1, (size_t)n);
}

/* Writes the record's fields and the bytes of its name, exactly its length of them */
void rec_show(const struct rec *r) {
    printf("id %lld tag %lld len %lld [", (long long)r->id, (long long)r->tag, (long long)r->name.n);
    fwrite(r->name.p, 1, (size_t)r->name.n, stdout);
    printf("]\n");
    fflush(stdout);
}

void rec_free(void *p) {
    free(p);
}
