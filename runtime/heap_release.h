/* The release entries, included by runtime.c after the free and leak paths. Not a
   standalone header: it reads the heap lock, the header layout, the image guard,
   and the free paths from the file that includes it.

   A release is the free the compiler places at the end of an owner's block, where
   nothing in the program wrote one. The program's explicit free keeps its entries,
   cool_gen_free_at above, and its meaning under --own=off and in a manual body; in
   a checked body under the releases an explicit free of a string takes the string
   release below and one of a *T takes cool_free_begin. A release differs in what it
   answers for a value that is not a heap block the program owns. A binding owned by a join
   may hold a literal on one path and a fresh block on another, so a release meets
   constants a free never should, and answers them with nothing to do rather than a
   fault:

     string   cool_release_str_at(p, loc)
     *T       cool_release_begin(p, gen, loc), then the glue of T, then
              cool_release_end(p, gen, loc) when begin answered true
     free(*T) cool_free_begin(p, gen, loc), the explicit free's begin
     glue     cool_release_defer(p, size, glue, loc), the drain a managed pointer's
              and a std container's glue hands its value to, see below

   loc is the "path:line" the fault sentences name, or null. The tests run in this
   order, and a fault comes before any write:

     1. null releases nothing;
     2. for a *T, a generation of 0 releases nothing: the pointer came from a using
        allocator or from a raw pointer, and the allocator may already have reset
        the memory, so not even its header is read. cool_free_begin lets such a
        pointer through, since an explicit free of it is the program's own claim;
     3. the first release a process runs checks the image guard once, see
        cool_image_self_test;
     4. an address in the program image is a constant, and releases nothing;
     5. an address off the payload boundary points into the middle of a block, a
        fault;
     6. a collected address is the collector's, and releases nothing;
     7. in a sanitizer or --heap-sites build, an address the heap never made is a
        fault, and one AddressSanitizer's heap freed is a double free, see
        heap_registry.h;
     8. a block whose size word carries the static bit releases nothing;
     9. for a *T, a generation other than the pointer's is a stale pointer, a fault;
    10. a parked block is a double free, a fault;
    11. then the block is freed, through the same retire the explicit free takes, so
        poison, the counters, and the parked list see one path. */

/* A constant the runtime holds in its own image, the probe the self test asks the
   image guard about. */
static const char cool_image_probe[] = "dusk release image probe";

static int cool_image_checked = 0;

/* The image guard is the one test that tells a constant from a heap block, and it
   can be inert at link time, not only by target: both of its bounds are weak
   symbols, a zero bound reads the guard off, and it names the image the program
   was linked as, never a shared object a library archive was linked into. Under an
   inert guard a release would read a header in front of a literal. So the first
   release asks the guard about a constant the runtime itself holds, and a guard
   that does not know it ends the process by name before any release reads a
   header. The answer is kept, so later releases pay one load. It runs at the first
   release rather than at startup so that a build --lib archive, which has no start
   of its own, is covered too. */
static void cool_image_self_test(const char *loc) {
    if (__atomic_load_n(&cool_image_checked, __ATOMIC_ACQUIRE)) {
        return;
    }
    if (!cool_in_image(cool_image_probe)) {
        cool_fault(COOL_F_INTERNAL, loc, "automatic release cannot tell constants from heap blocks in this link");
    }
    __atomic_store_n(&cool_image_checked, 1, __ATOMIC_RELEASE);
}

/* The registry's positive test, step 7: faults unless p is a live block the heap
   made. A block AddressSanitizer's heap freed is the fault the parking heap gives
   it later on, the stale pointer for a *T, whose generation moved, and the double
   free for a string. Compiles to nothing in a plain build. */
static void cool_release_verify(const void *p, bool isManaged, const char *loc) {
#ifdef COOL_REG_VERIFY
    pthread_mutex_lock(&cool_heap_lock);
    int state = cool_regset_state_locked(p);
    pthread_mutex_unlock(&cool_heap_lock);
    if (state == 2 && isManaged) {
        cool_fault(COOL_F_STALE, loc, "release of a stale pointer");
    }
    if (state == 2) {
        cool_fault(COOL_F_DOUBLE_FREE, loc, "double free");
    }
    if (state == 0) {
        cool_fault(COOL_F_BAD_FREE, loc, "release of an address the heap never made");
    }
#else
    (void)p;
    (void)isManaged;
    (void)loc;
#endif
}

/* Steps 3 to 7 for an address that is not null: 0 when the release has nothing to
   do, 1 when p reads as a block of the generational heap. isManaged says p is a
   *T's data rather than a string's. */
static int cool_release_heap_block(const void *p, bool isManaged, const char *loc) {
    cool_image_self_test(loc);
    if (cool_in_image(p)) {
        return 0;
    }
    if ((uintptr_t)p % COOL_PAYLOAD_ALIGN != 0) {
        cool_fault(COOL_F_BAD_FREE, loc, "release of a pointer into the middle of a block");
    }
    if (cool_gc_is_collected((void *)p)) {
        return 0;
    }
    cool_release_verify(p, isManaged, loc);
    return 1;
}

/* Releases an owned string: its data pointer p, whatever its length. Null, a
   constant, a collected block, and a static block are no ops. */
void cool_release_str_at(void *p, const char *loc) {
    if (!p || !cool_release_heap_block(p, false, loc)) {
        return;
    }
    // The unlocked fast path for a static block, as the free takes it; a leak that
    // lands after it is a no op under the lock too
    if (__atomic_load_n(COOL_GEN_SIZE_WORD(p), __ATOMIC_RELAXED) & COOL_GEN_STATIC_TAG) {
        return;
    }
#ifdef COOL_ASAN
    cool_asan_free_ex(p, loc, 1);
#else
    pthread_mutex_lock(&cool_heap_lock);
    cool_gen_free_locked_ex(p, loc, 1);
    pthread_mutex_unlock(&cool_heap_lock);
#endif
}

/* Steps 8 to 10 for a *T, under the heap lock: 0 for a static block, 1 for a live
   block of the pointer's generation, and the stale or double free fault otherwise.
   The answer is about this moment; a block another thread frees between the begin
   and the end has two owners, and the end's free names the double free. */
static bool cool_release_check_gen(void *p, int64_t gen, const char *loc) {
    pthread_mutex_lock(&cool_heap_lock);
    int64_t size = *COOL_GEN_SIZE_WORD(p);
    if (size & COOL_GEN_STATIC_TAG) {
        pthread_mutex_unlock(&cool_heap_lock);
        return false;
    }
    if (__atomic_load_n(COOL_GEN_GEN_WORD(p), __ATOMIC_SEQ_CST) != gen) {
        pthread_mutex_unlock(&cool_heap_lock);
        cool_fault(COOL_F_STALE, loc, "release of a stale pointer");
    }
    if (size & COOL_GEN_FREED_TAG) {
        pthread_mutex_unlock(&cool_heap_lock);
        cool_fault(COOL_F_DOUBLE_FREE, loc, "double free");
    }
    pthread_mutex_unlock(&cool_heap_lock);
    return true;
}

/* Opens the release of a managed pointer: p with the generation gen it carries.
   True means the pointee is a live block this release owns, so the caller runs the
   glue of T on it and then cool_release_end; false means there is nothing to do,
   for null, generation 0, a constant, a collected block, or a static block. */
bool cool_release_begin(void *p, int64_t gen, const char *loc) {
    if (!p || gen == 0) {
        return false;
    }
    if (!cool_release_heap_block(p, true, loc)) {
        return false;
    }
    return cool_release_check_gen(p, gen, loc);
}

/* Under a build that verifies releases, whether a generation 0 pointer names a block
   the heap made and marked static. The address set answers first, so no header is
   read in front of a using allocator's memory. A plain build cannot tell without
   that read, and answers false, and the free that follows names the constant. */
static bool cool_free_gen0_static(void *p) {
#ifdef COOL_REG_VERIFY
    pthread_mutex_lock(&cool_heap_lock);
    bool isStatic = cool_regset_state_locked(p) == 1 &&
        (*COOL_GEN_SIZE_WORD(p) & COOL_GEN_STATIC_TAG) != 0;
    pthread_mutex_unlock(&cool_heap_lock);
    return isStatic;
#else
    (void)p;
    return false;
#endif
}

/* The explicit free's begin, the twin of cool_release_begin with one difference: a
   generation 0 pointer answers true with no header read, since the program's own
   free of it goes to the allocator inside a using function or to the heap's free
   elsewhere, as it always has, and that free makes its own tests. The image test
   reads no header either, so it comes first: a constant answers false whatever
   generation it carries. A static block at generation 0 is the constant free fault,
   the sentence and status the heap's free gives it in a plain build, so a build that
   verifies names it here before any glue runs and every build ends the same way. */
bool cool_free_begin(void *p, int64_t gen, const char *loc) {
    if (!p) {
        return false;
    }
    cool_image_self_test(loc);
    if (cool_in_image(p)) {
        return false;
    }
    if (gen == 0) {
        if (cool_free_gen0_static(p)) {
            cool_const_free_fault(loc);
        }
        return true;
    }
    if (!cool_release_heap_block(p, true, loc)) {
        return false;
    }
    return cool_release_check_gen(p, gen, loc);
}

/* Closes a release or an explicit free its begin answered true for: frees the
   block, after the glue of its type ran on the payload. gen is the generation the
   begin was given. A block the glue freed through a cycle is the double free fault
   here, named at loc, in every build, whether the block is still parked or was
   handed out again before the end: a block parked has its freed bit set, and one
   handed out again carries a newer generation, so the end never frees the new
   tenant. A build that verifies asks the address set first, so an AddressSanitizer
   build names it without reading the header of a freed block. Generation 0 skips
   the generation test, and a generation 0 block a using allocator made is not in
   the set, so it goes to the free as before. */
void cool_release_end(void *p, int64_t gen, const char *loc) {
#ifdef COOL_REG_VERIFY
    pthread_mutex_lock(&cool_heap_lock);
    int state = cool_regset_state_locked(p);
    pthread_mutex_unlock(&cool_heap_lock);
    if (state == 2) {
        cool_fault(COOL_F_DOUBLE_FREE, loc, "double free");
    }
#endif
    if (gen != 0) {
        pthread_mutex_lock(&cool_heap_lock);
        bool isFreed = (*COOL_GEN_SIZE_WORD(p) & COOL_GEN_FREED_TAG) != 0;
        bool isMoved = __atomic_load_n(COOL_GEN_GEN_WORD(p), __ATOMIC_SEQ_CST) != gen;
        pthread_mutex_unlock(&cool_heap_lock);
        if (isFreed || isMoved) {
            cool_fault(COOL_F_DOUBLE_FREE, loc, "double free");
        }
    }
    cool_gen_free_at(p, loc);
}

/* The release drain, which keeps the stack of a release bounded whatever the shape of
   the value. The glue of a managed pointer and of a std container, the two kinds whose
   release reaches memory the value does not hold inline, hands the value's address to
   cool_release_defer with the glue that releases it. The first hand over on a thread
   opens the drain and runs that glue at once, on the value where it lies; a hand over
   inside it runs at once too, one level deeper, until COOL_DRAIN_DEPTH levels are open,
   and past that it copies the value onto the drain's list and returns. The drain runs
   the list, last in first out, until it is empty, each copy at the first level again,
   and then closes. A list a million nodes long, or a tree a hundred thousand deep,
   is released by turns of COOL_DRAIN_DEPTH levels with a list that stays short. A
   copy outlives the block it was copied from, which its own release may free before
   the copy runs, so a value the list holds is released after the block that held it;
   no release runs program code, so the order is seen only in which fault names a
   cycle. The list is the thread's own, and its storage is freed when the drain
   closes.

   The list is one buffer of bytes, each entry the value's bytes, rounded up to a word,
   with the glue, the location, and the size after them, so an entry costs the value
   and three words: forty bytes for a managed pointer, forty eight for a vector. An
   entry is taken off the top into a buffer of the drain loop's own before its glue
   runs, since that glue may push onto the list and move it; a value wider than that
   buffer, which no type the compiler emits today hands over, is copied into a block
   of its own for the time its glue runs. */
#define COOL_DRAIN_DEPTH 64
#define COOL_DRAIN_INLINE 56

typedef void (*cool_glue_fn)(void *, const char *);

typedef struct {
    cool_glue_fn fn;
    const char *loc;
    int64_t size;
} cool_drain_tail;

typedef struct {
    unsigned char *bytes;
    int64_t used;
    int64_t cap;
    int64_t depth;
} cool_drain;

static __thread cool_drain *cool_drain_open = NULL;

/* A value's size rounded up to a whole word, so every tail lies aligned */
static int64_t cool_drain_round(int64_t size) {
    return (size + 7) & ~(int64_t)7;
}

/* Copies a value onto the drain's list, its bytes and then its tail */
static void cool_drain_push(cool_drain *d, const void *src, int64_t size, cool_glue_fn fn, const char *loc) {
    int64_t need = d->used + cool_drain_round(size) + (int64_t)sizeof(cool_drain_tail);
    if (need > d->cap) {
        int64_t cap = d->cap > 0 ? d->cap * 2 : 4096;
        while (cap < need) {
            cap *= 2;
        }
        unsigned char *grown = (unsigned char *)realloc(d->bytes, (size_t)cap);
        if (!grown) {
            cool_fault(COOL_F_OOM, loc, "out of memory");
        }
        d->bytes = grown;
        d->cap = cap;
    }
    memcpy(d->bytes + d->used, src, (size_t)size);
    d->used += cool_drain_round(size);
    cool_drain_tail tail = { fn, loc, size };
    memcpy(d->bytes + d->used, &tail, sizeof(tail));
    d->used += (int64_t)sizeof(tail);
}

/* Takes the top entry off the list and runs its glue on a copy the list no longer
   holds, in the loop's own buffer or, for a value wider than it, a block of its own */
static void cool_drain_run_top(cool_drain *d) {
    cool_drain_tail tail;
    d->used -= (int64_t)sizeof(tail);
    memcpy(&tail, d->bytes + d->used, sizeof(tail));
    d->used -= cool_drain_round(tail.size);
    uint64_t local[COOL_DRAIN_INLINE / 8];
    void *value = local;
    if (tail.size > COOL_DRAIN_INLINE) {
        value = malloc((size_t)tail.size);
        if (!value) {
            cool_fault(COOL_F_OOM, tail.loc, "out of memory");
        }
    }
    memcpy(value, d->bytes + d->used, (size_t)tail.size);
    tail.fn(value, tail.loc);
    if (value != (void *)local) {
        free(value);
    }
}

/* Releases the value of size bytes at src through fn, the glue of its type, now or,
   past the drain's depth, once the levels open above it have closed. */
void cool_release_defer(void *src, int64_t size, cool_glue_fn fn, const char *loc) {
    cool_drain *d = cool_drain_open;
    if (d && d->depth >= COOL_DRAIN_DEPTH) {
        cool_drain_push(d, src, size, fn, loc);
        return;
    }
    if (d) {
        d->depth++;
        fn(src, loc);
        d->depth--;
        return;
    }
    cool_drain own = { NULL, 0, 0, 1 };
    cool_drain_open = &own;
    fn(src, loc);
    while (own.used > 0) {
        cool_drain_run_top(&own);
    }
    cool_drain_open = NULL;
    free(own.bytes);
}

/* A copy of a C library string as a static block, for a message the runtime hands
   the program from the C library's own storage, gai_strerror's text among them. A
   release, or a free, of such a pointer would read a header in front of bytes no
   allocator handed out, so the text is copied once into a block whose static bit
   is set, which every release passes over and every free names. Copies are kept by
   their text, so a message is copied once however often the library hands it out
   and from whatever buffer, and a buffer the library rewrote with new text is
   copied anew. The table holds COOL_STATIC_TEXT_CAP distinct texts, more than the
   C library's resolver and error messages number; a text past that is copied anew
   at every call, a static block that stays for the life of the process. Null
   answers null. A copy that cannot get memory is the out of memory fault, since a null
   answer would read as no message at all. */
#define COOL_STATIC_TEXT_CAP 64

static pthread_mutex_t cool_static_text_lock = PTHREAD_MUTEX_INITIALIZER;
static const char *cool_static_text_copy[COOL_STATIC_TEXT_CAP];
static int64_t cool_static_text_n = 0;

const char *cool_static_text(const char *msg) {
    if (!msg) {
        return NULL;
    }
    pthread_mutex_lock(&cool_static_text_lock);
    for (int64_t i = 0; i < cool_static_text_n; i++) {
        if (strcmp(cool_static_text_copy[i], msg) == 0) {
            const char *hit = cool_static_text_copy[i];
            pthread_mutex_unlock(&cool_static_text_lock);
            return hit;
        }
    }
    size_t len = strlen(msg);
    char *copy = (char *)cool_gen_alloc((int64_t)len + 1);
    if (!copy) {
        pthread_mutex_unlock(&cool_static_text_lock);
        cool_fault(COOL_F_OOM, NULL, "out of memory");
    }
    memcpy(copy, msg, len + 1);
    cool_gen_leak_at(copy, NULL);
    if (cool_static_text_n < COOL_STATIC_TEXT_CAP) {
        cool_static_text_copy[cool_static_text_n] = copy;
        cool_static_text_n++;
    }
    pthread_mutex_unlock(&cool_static_text_lock);
    return copy;
}

/* The registry scan: how many live blocks of the generational heap hold a word that
   points into [lo, lo + len), with up to cap of them written to hits. A block whose
   own payload starts in the range is the range's block and is skipped. It is the
   oracle that finds a pointer a call kept: release a block, then ask whether any
   live block still points into it. It reads the collector's snapshot of the
   registry and scans each payload a word at a time, through the size its tenant
   asked for, inside the free gate the collector holds over the same snapshot and
   scan, so an AddressSanitizer build never reads a block another thread frees
   meanwhile. A word another thread writes during the scan is still a race, so call
   it where no other thread writes the heap. It is built where
   the address set is, under --heap-sites and the sanitizers, and answers -1
   elsewhere. */
int64_t cool_heap_scan_range(const void *lo, int64_t len, void **hits, int64_t cap) {
#ifdef COOL_REG_VERIFY
    if (!lo || len <= 0) {
        return 0;
    }
    uintptr_t from = (uintptr_t)lo;
    uintptr_t to = from + (uintptr_t)len;
    void **ptrs = NULL;
    int64_t *sizes = NULL;
    cool_gen_scan_begin();
    int64_t n = cool_gen_registry_snapshot(&ptrs, &sizes);
    int64_t found = 0;
    for (int64_t i = 0; i < n; i++) {
        uintptr_t at = (uintptr_t)ptrs[i];
        if (at >= from && at < to) {
            continue;
        }
        for (int64_t off = 0; off + (int64_t)sizeof(uintptr_t) <= sizes[i]; off += (int64_t)sizeof(uintptr_t)) {
            uintptr_t word;
            memcpy(&word, (char *)ptrs[i] + off, sizeof word);
            if (word >= from && word < to) {
                if (hits && found < cap) {
                    hits[found] = ptrs[i];
                }
                found++;
                break;
            }
        }
    }
    cool_gen_scan_end();
    free(ptrs);
    free(sizes);
    return found;
#else
    (void)lo;
    (void)len;
    (void)hits;
    (void)cap;
    return -1;
#endif
}
