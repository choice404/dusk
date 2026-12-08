/* Drives the runtime's static bit setter from C, where no dusk expression reaches
   it yet: a collected block a leaked block alone points at, and two threads that
   leak the same blocks at once. */

#include <pthread.h>
#include <stdint.h>

void *cool_gen_alloc(int64_t size);
void *cool_gen_leak_at(void *p, const char *loc);
int64_t cool_gen_is_static(void *p);
int64_t cool_heap_live_blocks(void);
void *cool_collect_alloc(int64_t size);
void cool_gc_collect(void);
int64_t cool_gc_live_blocks(void);

/* A leak of a collected block leaves it to the collector, so it does not read as
   static; 1 when the leak handed the address back unchanged and not static */
int64_t rt_leak_collected(void) {
    char *c = cool_collect_alloc(32);
    void *back = cool_gen_leak_at(c, NULL);
    return back == c && cool_gen_is_static(c) == 0;
}

/* A leaked generational block stays one of the collector's roots: a collected
   block only it points at survives a collection. The pointer to the collected
   block lives only in the leaked block. A sweep bumps a collected block's
   generation, the word in front of its payload, so 1 when that word is
   unchanged after the collection, the block still live */
int64_t rt_leak_keeps_root(void) {
    int64_t **holder = cool_gen_alloc(sizeof(int64_t *));
    *holder = cool_collect_alloc(48);
    int64_t gen = (*holder)[-1];
    cool_gen_leak_at(holder, NULL);
    cool_gc_collect();
    return (*holder)[-1] == gen;
}

#define RT_RACE_BLOCKS 2000

static void *rt_race_blocks[RT_RACE_BLOCKS];

/* One racer: leaks every block of the shared array, first to last */
static void *rt_race_one(void *arg) {
    (void)arg;
    for (int i = 0; i < RT_RACE_BLOCKS; i++) {
        cool_gen_leak_at(rt_race_blocks[i], NULL);
    }
    return NULL;
}

/* Two threads leak the same blocks at once. Every block must end static and leave
   the live count exactly once, so the answer is the number of blocks the live
   count dropped by, RT_RACE_BLOCKS when the two agree, or -1 when a thread could
   not start or a block did not end static */
int64_t rt_leak_race(void) {
    for (int i = 0; i < RT_RACE_BLOCKS; i++) {
        rt_race_blocks[i] = cool_gen_alloc(16 + (i % 5) * 8);
        if (!rt_race_blocks[i]) {
            return -1;
        }
    }
    int64_t before = cool_heap_live_blocks();
    pthread_t a;
    pthread_t b;
    if (pthread_create(&a, NULL, rt_race_one, NULL) != 0) {
        return -1;
    }
    if (pthread_create(&b, NULL, rt_race_one, NULL) != 0) {
        pthread_join(a, NULL);
        return -1;
    }
    pthread_join(a, NULL);
    pthread_join(b, NULL);
    for (int i = 0; i < RT_RACE_BLOCKS; i++) {
        if (cool_gen_is_static(rt_race_blocks[i]) != 1) {
            return -1;
        }
    }
    return before - cool_heap_live_blocks();
}

/* 1 when a and b are the same address, which dusk's == does not answer for pointers */
int64_t rt_same(void *a, void *b) {
    return a == b;
}

void *cool_gen_leak_gen_at(void *p, int64_t gen, const char *loc);
void cool_gen_free_at(void *p, const char *loc);

/* The generation word in front of a payload, the one a managed pointer carries */
static int64_t rt_gen_of(void *p) {
    return ((int64_t *)p)[-1];
}

/* A leak that carries the block's own generation marks it static; 1 when it did */
int64_t rt_leak_gen_ok(void) {
    void *p = cool_gen_alloc(32);
    void *back = cool_gen_leak_gen_at(p, rt_gen_of(p), "tests/runtime/rt_leak.c");
    void *again = cool_gen_leak_gen_at(p, rt_gen_of(p), "tests/runtime/rt_leak.c");
    return back == p && again == p && cool_gen_is_static(p) == 1;
}

/* A leak through a pointer whose block was freed since, and handed out again when
   the size class reuses it, is the stale fault; answers only if it was not */
int64_t rt_leak_gen_stale(void) {
    void *p = cool_gen_alloc(32);
    int64_t gen = rt_gen_of(p);
    cool_gen_free_at(p, NULL);
    void *q = cool_gen_alloc(32);
    cool_gen_leak_gen_at(p, gen, "tests/runtime/rt_leak.c");
    return q == p;
}

/* A leak of an address sixteen bytes into a block, carrying the block's generation,
   reads the owner's payload where a generation would be and is the stale fault;
   answers only if it was not */
int64_t rt_leak_gen_interior(void) {
    int64_t *p = cool_gen_alloc(64);
    int64_t gen = rt_gen_of(p);
    p[1] = gen + 1;
    cool_gen_leak_gen_at(p + 2, gen, "tests/runtime/rt_leak.c");
    return 0;
}
