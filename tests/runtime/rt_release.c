/* Drives the runtime's release entries from C, where no dusk code calls them yet:
   what a release answers for each kind of value a binding owned by a join can hold,
   the faults it names, the environment glue of a spawn or a submit that never runs
   its body, and the static copy of a C library message. Each check answers 1 when
   it holds, or a count where it says so; a fault check answers only when it did not
   fault. */

#include <netdb.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>

void *cool_gen_alloc(int64_t size);
void cool_gen_free_at(void *p, const char *loc);
void *cool_gen_leak_at(void *p, const char *loc);
int64_t cool_gen_is_static(void *p);
int64_t cool_heap_live_blocks(void);
void *cool_collect_alloc(int64_t size);
void cool_release_str_at(void *p, const char *loc);
bool cool_release_begin(void *p, int64_t gen, const char *loc);
bool cool_free_begin(void *p, int64_t gen, const char *loc);
void cool_release_end(void *p, int64_t gen, const char *loc);
const char *cool_static_text(const char *msg);
void *cool_thread_spawn_g(void *fn, void *env, void *glue);
int64_t cool_pool_submit_g(void *fn, void *env, void *glue);
int64_t cool_heap_scan_range(const void *lo, int64_t len, void **hits, int64_t cap);

#define RT_LOC "tests/runtime/rt_release.c"

/* The generation word in front of a payload, the one a managed pointer carries */
static int64_t rt_gen_of(void *p) {
    return ((int64_t *)p)[-1];
}

/* A heap string of n bytes and its NUL, as the runtime mints one */
static char *rt_text(const char *s) {
    size_t n = strlen(s);
    char *p = cool_gen_alloc((int64_t)n + 1);
    memcpy(p, s, n + 1);
    return p;
}

/* Null, a literal, a static block, and a collected block release nothing, and a
   heap string is freed: the live count drops by exactly the one heap string */
int64_t rt_release_str_kinds(void) {
    char *leaked = cool_gen_leak_at(rt_text("kept"), NULL);
    void *collected = cool_collect_alloc(24);
    char *owned = rt_text("owned");
    int64_t before = cool_heap_live_blocks();
    cool_release_str_at(NULL, RT_LOC);
    cool_release_str_at((void *)"a literal", RT_LOC);
    cool_release_str_at(leaked, RT_LOC);
    cool_release_str_at(collected, RT_LOC);
    int64_t mid = cool_heap_live_blocks();
    cool_release_str_at(owned, RT_LOC);
    return mid == before && cool_heap_live_blocks() == before - 1 && cool_gen_is_static(leaked) == 1;
}

/* An argv string is a static block outside the heap's registry: a release passes
   over it, twice, in every build, a verifying one included */
int64_t rt_release_argv(char *p) {
    int64_t before = cool_heap_live_blocks();
    cool_release_str_at(p, RT_LOC);
    cool_release_str_at(p, RT_LOC);
    return cool_gen_is_static(p) == 1 && cool_heap_live_blocks() == before;
}

/* A managed pointer at its own generation opens a release, and the end frees it;
   generation 0, a static block, and null open nothing */
int64_t rt_release_ptr_kinds(void) {
    void *p = cool_gen_alloc(48);
    void *leaked = cool_gen_leak_at(cool_gen_alloc(48), NULL);
    int64_t before = cool_heap_live_blocks();
    bool isNull = cool_release_begin(NULL, 1, RT_LOC);
    bool isZero = cool_release_begin(p, 0, RT_LOC);
    bool isStatic = cool_release_begin(leaked, rt_gen_of(leaked), RT_LOC);
    bool isLive = cool_release_begin(p, rt_gen_of(p), RT_LOC);
    int64_t mid = cool_heap_live_blocks();
    if (isLive) {
        cool_release_end(p, rt_gen_of(p), RT_LOC);
    }
    return !isNull && !isZero && !isStatic && isLive && mid == before && cool_heap_live_blocks() == before - 1;
}

/* A generation 0 pointer is never released automatically and is still freed by an
   explicit free: the release leaves the block live, the free's begin answers true,
   and the end frees it */
int64_t rt_free_gen_zero_still_frees(void) {
    void *p = cool_gen_alloc(40);
    int64_t before = cool_heap_live_blocks();
    bool isReleased = cool_release_begin(p, 0, RT_LOC);
    int64_t mid = cool_heap_live_blocks();
    bool isFreed = cool_free_begin(p, 0, RT_LOC);
    if (isFreed) {
        cool_release_end(p, 0, RT_LOC);
    }
    return !isReleased && mid == before && isFreed && cool_heap_live_blocks() == before - 1;
}

/* A generation 0 pointer into memory an allocator already handed back reads no
   word of it: AddressSanitizer reports any load, so a clean run answers 1 */
int64_t rt_release_after_reset_untouched(void) {
    char *arena = malloc(256);
    if (!arena) {
        return 0;
    }
    void *inside = arena + 64;
    free(arena);
    return !cool_release_begin(inside, 0, RT_LOC);
}

/* A managed pointer whose block was freed since is the stale fault; answers only
   if it was not */
int64_t rt_release_stale(void) {
    void *p = cool_gen_alloc(32);
    int64_t gen = rt_gen_of(p);
    cool_gen_free_at(p, NULL);
    return cool_release_begin(p, gen, RT_LOC);
}

/* A string released twice is the double free fault; answers only if it was not */
int64_t rt_release_twice(void) {
    char *s = rt_text("twice");
    cool_release_str_at(s, RT_LOC);
    cool_release_str_at(s, RT_LOC);
    return 0;
}

/* An address eight bytes into a block is the interior fault; answers only if it
   was not */
int64_t rt_release_interior(void) {
    char *s = rt_text("an owned string of some length");
    cool_release_str_at(s + 8, RT_LOC);
    return 0;
}

/* An address the heap never made, a buffer on this stack on the payload boundary, is
   named by a sanitizer or --heap-sites build's registry test; answers only if it was
   not. Only those builds run it: a plain build would read a header out of the stack */
int64_t rt_release_unknown(void) {
    _Alignas(16) char frame[64];
    memset(frame, 0, sizeof frame);
    cool_release_str_at(frame + 32, RT_LOC);
    return 0;
}

/* The same for a block C's own malloc made */
int64_t rt_release_unknown_malloc(void) {
    char *c = aligned_alloc(16, 64);
    if (!c) {
        return 0;
    }
    memset(c, 0, 64);
    cool_release_str_at(c + 32, RT_LOC);
    return 0;
}

/* A C library message is copied once into a static block: the same text answers
   the same copy from any buffer, a buffer rewritten with new text answers a new
   copy, the copy is static and equal, and a release of it frees nothing */
int64_t rt_static_text(void) {
    const char *src = gai_strerror(EAI_NONAME);
    const char *a = cool_static_text(src);
    const char *b = cool_static_text(src);
    char buf[128];
    snprintf(buf, sizeof buf, "%s", src);
    bool isSameText = cool_static_text(buf) == a;
    snprintf(buf, sizeof buf, "a rewritten message");
    const char *c = cool_static_text(buf);
    bool isNewText = c != a && strcmp(c, "a rewritten message") == 0;
    int64_t before = cool_heap_live_blocks();
    cool_release_str_at((void *)a, RT_LOC);
    return a == b && a != src && strcmp(a, src) == 0 && cool_gen_is_static((void *)a) == 1 &&
           isSameText && isNewText && cool_heap_live_blocks() == before && cool_static_text(NULL) == NULL;
}

/* Whether a message the program got back from the runtime is static, and that a
   release of it leaves the live count where it was: 1 when both hold */
int64_t rt_message_is_static(void *p) {
    int64_t before = cool_heap_live_blocks();
    cool_release_str_at(p, RT_LOC);
    return cool_gen_is_static(p) == 1 && cool_heap_live_blocks() == before;
}

/* The first byte of a fresh block, which poison fills with 0xA5 */
int64_t rt_fresh_byte(void) {
    unsigned char *p = cool_gen_alloc(32);
    int64_t b = p[0];
    cool_gen_free_at(p, NULL);
    return b;
}

/* An environment whose glue counts its runs and frees the string it owns */
typedef struct {
    char *owned;
} rt_env;

static int64_t rt_glue_runs = 0;

static void rt_env_glue(void *env) {
    rt_env *e = env;
    cool_release_str_at(e->owned, RT_LOC);
    e->owned = NULL;
    __atomic_fetch_add(&rt_glue_runs, 1, __ATOMIC_SEQ_CST);
}

static void rt_body(void *env) {
    (void)env;
}

static void *rt_fn_ptr(void (*fn)(void *)) {
    void *p;
    memcpy(&p, &fn, sizeof p);
    return p;
}

static rt_env *rt_env_new(void) {
    rt_env *e = malloc(sizeof *e);
    if (e) {
        e->owned = rt_text("captured");
    }
    return e;
}

/* A submit the pool refuses, before any start, runs the environment's glue once and
   frees the environment: the live count returns to where it was */
int64_t rt_submit_refused_glue(void) {
    rt_glue_runs = 0;
    int64_t before = cool_heap_live_blocks();
    rt_env *e = rt_env_new();
    if (!e) {
        return 0;
    }
    int64_t rc = cool_pool_submit_g(rt_fn_ptr(rt_body), e, rt_fn_ptr(rt_env_glue));
    return rc == 1 && rt_glue_runs == 1 && cool_heap_live_blocks() == before;
}

/* A spawn whose thread cannot start, under a process limit of one, runs the glue
   once and frees the environment. The limit is put back before the answer. Answers
   -1 when the limit could not be set or the thread started anyway */
int64_t rt_spawn_failed_glue(void) {
    rt_glue_runs = 0;
    struct rlimit old;
    if (getrlimit(RLIMIT_NPROC, &old) != 0) {
        return -1;
    }
    struct rlimit low = old;
    low.rlim_cur = 1;
    int64_t before = cool_heap_live_blocks();
    rt_env *e = rt_env_new();
    if (!e || setrlimit(RLIMIT_NPROC, &low) != 0) {
        return -1;
    }
    void *rec = cool_thread_spawn_g(rt_fn_ptr(rt_body), e, rt_fn_ptr(rt_env_glue));
    setrlimit(RLIMIT_NPROC, &old);
    if (rec) {
        return -1;
    }
    return rt_glue_runs == 1 && cool_heap_live_blocks() == before;
}

#define RT_STATIC_BLOCKS 2000

static void *rt_static_blocks[RT_STATIC_BLOCKS];

static void *rt_release_all(void *arg) {
    (void)arg;
    for (int i = 0; i < RT_STATIC_BLOCKS; i++) {
        cool_release_str_at(rt_static_blocks[i], RT_LOC);
    }
    return NULL;
}

static void *rt_leak_all(void *arg) {
    (void)arg;
    for (int i = 0; i < RT_STATIC_BLOCKS; i++) {
        cool_gen_leak_at(rt_static_blocks[i], NULL);
    }
    return NULL;
}

/* Two threads release static blocks while a third leaks them again: every release
   is a no op, the bit is read and written with no race, and every block stays
   static. Answers the number of blocks still static, RT_STATIC_BLOCKS when all are,
   or -1 when a thread could not start */
int64_t rt_release_static_race(void) {
    for (int i = 0; i < RT_STATIC_BLOCKS; i++) {
        rt_static_blocks[i] = cool_gen_leak_at(rt_text("static"), NULL);
    }
    pthread_t t[3];
    int started = 0;
    for (; started < 3; started++) {
        if (pthread_create(&t[started], NULL, started == 2 ? rt_leak_all : rt_release_all, NULL) != 0) {
            break;
        }
    }
    for (int i = 0; i < started; i++) {
        pthread_join(t[i], NULL);
    }
    if (started != 3) {
        return -1;
    }
    int64_t still = 0;
    for (int i = 0; i < RT_STATIC_BLOCKS; i++) {
        still += cool_gen_is_static(rt_static_blocks[i]);
    }
    return still;
}

/* The registry scan over a fresh block: one holder points at its start, one into
   its middle, one at nothing. Answers the count the scan found when both holders
   are the hits it names, 100 plus the count when the hits are wrong, and the scan's
   -1 in a build without the address set */
int64_t rt_heap_scan(void) {
    char *target = cool_gen_alloc(64);
    void **atStart = cool_gen_alloc(16);
    void **inside = cool_gen_alloc(16);
    void **neither = cool_gen_alloc(16);
    atStart[0] = target;
    atStart[1] = NULL;
    inside[0] = NULL;
    inside[1] = target + 40;
    neither[0] = NULL;
    neither[1] = NULL;
    void *hits[4] = {NULL, NULL, NULL, NULL};
    int64_t n = cool_heap_scan_range(target, 64, hits, 4);
    if (n < 0) {
        return n;
    }
    bool hasStart = false;
    bool hasInside = false;
    for (int64_t i = 0; i < n && i < 4; i++) {
        hasStart = hasStart || hits[i] == (void *)atStart;
        hasInside = hasInside || hits[i] == (void *)inside;
    }
    int64_t answer = (n == 2 && hasStart && hasInside) ? n : 100 + n;
    cool_gen_free_at(neither, RT_LOC);
    cool_gen_free_at(inside, RT_LOC);
    cool_gen_free_at(atStart, RT_LOC);
    cool_gen_free_at(target, RT_LOC);
    return answer;
}

/* A constant and a static block at generation 0: the explicit free's begin answers
   false for the constant in every build, and 1 is the answer to check */
int64_t rt_free_begin_constant(void) {
    return !cool_free_begin((void *)"a literal", 0, RT_LOC) && !cool_free_begin((void *)"a literal", 7, RT_LOC);
}

/* A release whose end runs twice, as glue that freed its block through a cycle
   would: the second end is the double free fault, by name in every build */
int64_t rt_release_end_twice(void) {
    void *p = cool_gen_alloc(32);
    int64_t gen = rt_gen_of(p);
    if (cool_release_begin(p, gen, RT_LOC)) {
        cool_release_end(p, gen, RT_LOC);
        cool_release_end(p, gen, RT_LOC);
    }
    return 0;
}

/* A release whose glue frees the block, and an allocation of the same size takes
   it before the end runs: the end is the double free fault and the new tenant
   stays live. Prints whether the address came back, which only the parking heap
   does */
int64_t rt_release_end_reused(void) {
    void *p = cool_gen_alloc(32);
    int64_t gen = rt_gen_of(p);
    if (!cool_release_begin(p, gen, RT_LOC)) {
        return 0;
    }
    cool_gen_free_at(p, RT_LOC);
    void *q = cool_gen_alloc(32);
    printf("reused: %d\n", q == p);
    fflush(stdout);
    cool_release_end(p, gen, RT_LOC);
    return 0;
}

/* A static block at generation 0 sent to the explicit free's begin: the constant
   free fault, in every build */
int64_t rt_free_begin_static_gen0(void) {
    void *p = cool_gen_leak_at(cool_gen_alloc(24), NULL);
    if (cool_free_begin(p, 0, RT_LOC)) {
        cool_release_end(p, 0, RT_LOC);
    }
    return 0;
}

/* The release drain over values of three widths, 24 bytes, the 56 the loop's own
   buffer holds, and 120, wider than it: a chain 60 levels deep that then fans out three
   ways at each level to 68, so the drain's depth is passed at every width and the list
   grows while the glue of a value taken off it still runs. Each value holds a heap
   block naming it and a fill its width and depth decide; the glue checks both, frees
   the block, and hands over its children. Answers 1 when every value was released
   once, each fill and name read back whole, and the live count is back where it began. */
void cool_release_defer(void *src, int64_t size, void (*fn)(void *, const char *), const char *loc);

#define RT_DRAIN_TOP 68
#define RT_DRAIN_FAN_AT 60

typedef struct {
    int64_t depth;
    int64_t size;
    int64_t *name;
    uint64_t fill[12];
} rt_drain_val;

static int64_t rt_drain_seen = 0;
static int64_t rt_drain_bad = 0;
static int64_t rt_drain_next = 0;

static int64_t rt_drain_width(int64_t depth) {
    int64_t widths[3] = { 24, 56, 120 };
    return widths[depth % 3];
}

static uint64_t rt_drain_word(int64_t depth, int64_t size, int64_t i) {
    return (uint64_t)(depth * 1000003 + size * 101 + i);
}

static void rt_drain_glue(void *v, const char *loc);

/* Builds a value at the given depth on this frame and hands it to the drain */
static void rt_drain_hand(int64_t depth, const char *loc) {
    rt_drain_val val;
    memset(&val, 0, sizeof(val));
    val.depth = depth;
    val.size = rt_drain_width(depth);
    val.name = cool_gen_alloc(8);
    *val.name = rt_drain_next++;
    int64_t words = (val.size - 24) / 8;
    for (int64_t i = 0; i < words; i++) {
        val.fill[i] = rt_drain_word(depth, val.size, i);
    }
    cool_release_defer(&val, val.size, rt_drain_glue, loc);
    // A value the drain copied aside is not read through this frame again
    memset(&val, 0xA5, sizeof(val));
}

static void rt_drain_glue(void *v, const char *loc) {
    rt_drain_val *val = (rt_drain_val *)v;
    rt_drain_seen++;
    if (val->size != rt_drain_width(val->depth) || *val->name < 0 || *val->name >= rt_drain_next) {
        rt_drain_bad++;
    }
    int64_t words = (val->size - 24) / 8;
    for (int64_t i = 0; i < words; i++) {
        if (val->fill[i] != rt_drain_word(val->depth, val->size, i)) {
            rt_drain_bad++;
        }
    }
    cool_gen_free_at(val->name, loc);
    if (val->depth == RT_DRAIN_TOP) {
        return;
    }
    int64_t fan = val->depth >= RT_DRAIN_FAN_AT ? 3 : 1;
    int64_t depth = val->depth;
    for (int64_t k = 0; k < fan; k++) {
        rt_drain_hand(depth + 1, loc);
    }
}

/* The count of values the tree holds below and at a depth */
static int64_t rt_drain_count(int64_t depth) {
    if (depth == RT_DRAIN_TOP) {
        return 1;
    }
    int64_t fan = depth >= RT_DRAIN_FAN_AT ? 3 : 1;
    return 1 + fan * rt_drain_count(depth + 1);
}

int64_t rt_drain_widths(void) {
    int64_t before = cool_heap_live_blocks();
    rt_drain_seen = 0;
    rt_drain_bad = 0;
    rt_drain_hand(0, RT_LOC);
    return rt_drain_seen == rt_drain_count(0) && rt_drain_bad == 0 && rt_drain_next == rt_drain_seen &&
        cool_heap_live_blocks() == before;
}
