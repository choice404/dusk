/* The payload boundary the free path's interior test relies on. Every address a
   free can legally reclaim must start on min(16, alignof(max_align_t)): a
   generational payload, in every size class and again after the class lists hand
   the block back out, a runtime record, a collected payload, and a static argv
   string. The file is compiled in through the @csource of
   examples/runtime_payload_alignment.dusk, so it runs against the heap layout of
   whichever build runs that program, the plain one, --release, --heap-sites with
   its site prefix, and --sanitize=address with its exact mallocs and prefix. Each
   line counts what it checked and how many missed the boundary. */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

void *cool_gen_alloc(int64_t size);
void cool_gen_free_at(void *p, const char *loc);
void *cool_handle_alloc(int64_t size);
void cool_handle_free(void *p);
void *cool_collect_alloc(int64_t size);
void *cool_argv_strings(int32_t argc, char **argv);
int64_t cool_heap_live_blocks(void);

#define BOUNDARY ((uintptr_t)(_Alignof(max_align_t) < 16 ? _Alignof(max_align_t) : 16))

/* The largest request the sweep makes, four MiB */
#define SWEEP_MAX ((int64_t)1 << 22)

static const char *LOC = "tests/runtime/runtime_payload_alignment.c";

/* The heap's class arithmetic, restated so the sweep visits every class it uses */
static int64_t class_of(int64_t size) {
    if (size <= 1016) {
        return (size + 7) >> 4;
    }
    uint64_t m = (uint64_t)size - 1;
    int64_t e = 63 - (int64_t)__builtin_clzll(m);
    int64_t j = (int64_t)((m >> (e - 3)) & 7);
    return 64 + 8 * (e - 9) + j;
}

static int64_t cap_of(int64_t cls) {
    if (cls < 64) {
        return 16 * cls + 8;
    }
    int64_t e = 9 + (cls - 64) / 8;
    int64_t j = (cls - 64) % 8;
    return (9 + j) << (e - 3);
}

static int misaligned(const void *p) {
    return p == NULL || (uintptr_t)p % BOUNDARY != 0;
}

/* One block at the smallest and one at the largest size of every class, written
   at both ends, then freed through the language's free, which would fault by name
   on a payload off the boundary */
static int64_t sweep(const char *what) {
    static void *blocks[1024];
    int64_t n = 0;
    int64_t bad = 0;
    int64_t classes = 0;
    for (int64_t s = 0; s <= SWEEP_MAX;) {
        int64_t c = class_of(s);
        int64_t top = cap_of(c);
        int64_t sizes[2] = { s, top };
        for (int k = 0; k < 2; k++) {
            unsigned char *p = cool_gen_alloc(sizes[k]);
            bad += misaligned(p);
            if (p && sizes[k] > 0) {
                p[0] = 1;
                p[sizes[k] - 1] = 1;
            }
            blocks[n++] = p;
        }
        classes++;
        s = top + 1;
    }
    for (int64_t i = 0; i < n; i++) {
        cool_gen_free_at(blocks[i], LOC);
    }
    printf("%s: %lld classes, %lld blocks, %lld off the boundary\n", what, (long long)classes, (long long)n,
           (long long)bad);
    return bad;
}

/* Runs every check and answers how many payloads missed the boundary */
int64_t rt_payload_alignment(void) {
    int64_t bad = 0;
    int64_t live = cool_heap_live_blocks();
    printf("boundary: %d\n", (int)BOUNDARY);
    bad += sweep("generational");
    bad += sweep("reused");

    static const int64_t record_sizes[] = { 1, 8, 40, 48, 100, 1000, 5000 };
    int64_t rbad = 0;
    int64_t rn = (int64_t)(sizeof record_sizes / sizeof record_sizes[0]);
    for (int64_t i = 0; i < rn; i++) {
        void *p = cool_handle_alloc(record_sizes[i]);
        rbad += misaligned(p);
        cool_handle_free(p);
    }
    printf("records: %lld blocks, %lld off the boundary\n", (long long)rn, (long long)rbad);
    bad += rbad;

    int64_t cbad = 0;
    int64_t cn = 0;
    for (int64_t size = 0; size <= 4096; size += 83) {
        void *p = cool_collect_alloc(size);
        cbad += misaligned(p);
        cn++;
        // A collected payload passes the interior test and is the collector's
        cool_gen_free_at(p, LOC);
    }
    printf("collected: %lld blocks, %lld off the boundary\n", (long long)cn, (long long)cbad);
    bad += cbad;

    // One argv block per length from 0 to 40 bytes, each copy minted with the
    // build's whole prefix
    static char text[48];
    int64_t sbad = 0;
    for (int i = 0; i <= 40; i++) {
        memset(text, 'a', sizeof text);
        text[i] = 0;
        char *one[1] = { text };
        struct {
            const char *p;
            int64_t n;
        } *v = cool_argv_strings(1, one);
        sbad += misaligned(v[0].p);
    }
    printf("static strings: 41 blocks, %lld off the boundary\n", (long long)sbad);
    bad += sbad;

    if (cool_heap_live_blocks() != live) {
        printf("live blocks moved from %lld to %lld\n", (long long)live, (long long)cool_heap_live_blocks());
        bad++;
    }
    fflush(stdout);
    return bad;
}
