/* The generational heap's block registry and its counters, included by runtime.c
   after the site prefix. Not a standalone header: it reads the heap lock and the
   header layout from the file that includes it, and every function here but the
   snapshot is called with the heap lock held.

   An AddressSanitizer build puts two more words in front of a block, ahead of the
   site words of a --heap-sites build, so every word the emitted IR and the site
   report read stays where it was:

       address            [slot][flags][size][gen] payload                COOL_GEN_PRE = 16
       address + sites    [slot][flags][site][chain][size][gen] payload   COOL_GEN_PRE = 32

   slot is the block's index in the registry, which a real free needs to remove
   it, and flags marks a runtime record, see heap_asan.h. Both prefixes are
   multiples of sixteen bytes, so the payload keeps the sixteen byte alignment
   malloc hands back. The mint is the one place that steps from the address malloc
   handed back to the payload, and COOL_GEN_BASE is the one inverse of it. */

#ifdef COOL_ASAN
#define COOL_ASAN_PRE 16
#else
#define COOL_ASAN_PRE 0
#endif

#define COOL_GEN_PRE (COOL_SITE_PRE + COOL_ASAN_PRE)

/* The address malloc handed back for a block, from its payload. */
#define COOL_GEN_BASE(p) ((char *)(p) - COOL_GEN_HDR - COOL_GEN_PRE)

#ifdef COOL_ASAN
#define COOL_GEN_SLOT_WORD(p) ((int64_t *)COOL_GEN_BASE(p))
#define COOL_GEN_FLAGS_WORD(p) ((int64_t *)(COOL_GEN_BASE(p) + 8))
#endif

#ifdef COOL_ASAN
/* A break in the heap's own bookkeeping, which no dusk program can cause through
   the language, named rather than left to corrupt the heap further. */
__attribute__((noreturn)) static void cool_heap_internal(const char *what) {
    cool_fault(COOL_F_INTERNAL, NULL, "internal error: %s", what);
}
#endif

/* Block registry. One entry per generational block the heap holds, with its
   payload capacity, so the collector can scan every live generational block as a
   root region.

   In every build but AddressSanitizer's the table is append only. A block's
   address never goes back to libc and its class never changes, so a block's
   address and capacity are fixed for the life of the process and one entry
   describes it forever. What changes across reuse is the size of the payload the
   current tenant asked for, and that lives in the block's own size word, as does
   liveness: the parked bit says it. So a mint appends, a reuse touches nothing,
   and a free touches nothing.

   The collector copies a snapshot under the lock, keeping only the live
   entries, and scans it released, so a block another thread frees mid scan is
   still mapped, parked not returned, and reads only over retain. Under
   AddressSanitizer the program's blocks really go back to libc and a free removes
   the entry, so there the scan holds the free gate of heap_asan.h from before the
   snapshot to after the scan, and no block the snapshot names is freed under it. */
static void **cool_reg_ptr = NULL;
static int64_t *cool_reg_room = NULL;
static int64_t cool_reg_n = 0;
static int64_t cool_reg_cap = 0;

/* The gauge's counters: live blocks, the bytes their tenants asked for, and the
   capacity of every block minted, live or parked. Written only with the heap
   lock held, on paths that already take it; heap_gauge.h reads them. */
static int64_t cool_heap_blocks = 0;
static int64_t cool_heap_bytes = 0;
static int64_t cool_heap_held = 0;

/* The address set behind the release entries' positive test. A sanitizer build or
   a --heap-sites build keeps every payload the heap minted in an open addressed
   table keyed by address, so a release can ask whether an address is a block the
   heap made before it reads a header word in front of it: a stack address, a C
   library string, or C memory in an owned slot is then a fault by name rather than
   a header read out of whatever sits sixteen bytes ahead. A plain build keeps no
   table, and the test compiles to nothing.

   Every payload is sixteen byte aligned, so the low four bits of an entry are free
   and carry its state: an entry is the address of a live block, or the address with
   COOL_REGSET_FREED for a block AddressSanitizer's heap really freed, which answers
   a second release as the double free it is. A slot holding 0 is empty. A parking
   build never frees a block back to libc, so there every entry stays live and the
   parked bit in the header answers a double free. The table grows at three
   quarters full, and a grow drops the freed entries when they outnumber the live
   ones, so a long run under AddressSanitizer keeps it near the size of the live
   heap; a release of a block freed before that drop reads as one the heap never
   made. */
#if defined(COOL_ASAN) || defined(COOL_HEAP_SITES) || defined(COOL_TSAN)
#define COOL_REG_VERIFY 1
#endif

#ifdef COOL_REG_VERIFY

#define COOL_REGSET_FREED ((uintptr_t)1)
#define COOL_REGSET_ADDR(e) ((e) & ~(uintptr_t)15)

static uintptr_t *cool_regset = NULL;
static int64_t cool_regset_cap = 0;
static int64_t cool_regset_used = 0;
static int64_t cool_regset_freed = 0;

/* The first slot an address probes, folded into the table's power of two. */
static int64_t cool_regset_home(uintptr_t a, int64_t cap) {
    uint64_t x = (uint64_t)(a >> 4) * 0x9E3779B97F4A7C15ULL;
    return (int64_t)((x ^ (x >> 29)) & (uint64_t)(cap - 1));
}

/* The slot that holds the address, live or freed, or -1 when no slot does. */
static int64_t cool_regset_find_locked(uintptr_t a) {
    if (cool_regset_cap == 0) {
        return -1;
    }
    int64_t i = cool_regset_home(a, cool_regset_cap);
    while (cool_regset[i] != 0) {
        if (COOL_REGSET_ADDR(cool_regset[i]) == a) {
            return i;
        }
        i = (i + 1) & (cool_regset_cap - 1);
    }
    return -1;
}

/* Stores an entry into the first empty slot of a table that holds no entry for
   its address. */
static void cool_regset_put(uintptr_t *tab, int64_t cap, uintptr_t e) {
    int64_t i = cool_regset_home(COOL_REGSET_ADDR(e), cap);
    while (tab[i] != 0) {
        i = (i + 1) & (cap - 1);
    }
    tab[i] = e;
}

/* Rebuilds the table at twice its size, or at its size when freed entries
   outnumber live ones, which are then dropped. Out of memory is fatal, as it is
   for the registry, since a table that lost an entry would fault a live block. */
static void cool_regset_grow_locked(void) {
    int64_t live = cool_regset_used - cool_regset_freed;
    int isDropping = cool_regset_freed > live;
    int64_t ncap = cool_regset_cap ? cool_regset_cap : 1024;
    if (!isDropping && cool_regset_cap) {
        ncap = cool_regset_cap * 2;
    }
    uintptr_t *tab = calloc((size_t)ncap, sizeof(uintptr_t));
    if (!tab) {
        pthread_mutex_unlock(&cool_heap_lock);
        cool_fault(COOL_F_OOM, NULL, "out of memory");
    }
    int64_t used = 0;
    int64_t freed = 0;
    for (int64_t i = 0; i < cool_regset_cap; i++) {
        uintptr_t e = cool_regset[i];
        if (e == 0 || (isDropping && (e & COOL_REGSET_FREED))) {
            continue;
        }
        cool_regset_put(tab, ncap, e);
        used++;
        freed += (e & COOL_REGSET_FREED) ? 1 : 0;
    }
    free(cool_regset);
    cool_regset = tab;
    cool_regset_cap = ncap;
    cool_regset_used = used;
    cool_regset_freed = freed;
}

/* Records a block the heap just minted as live. An address AddressSanitizer's heap
   freed before and malloc handed back again turns its freed entry live. */
static void cool_regset_add_locked(void *p) {
    uintptr_t a = (uintptr_t)p;
    int64_t at = cool_regset_find_locked(a);
    if (at >= 0) {
        if (cool_regset[at] & COOL_REGSET_FREED) {
            cool_regset_freed--;
        }
        cool_regset[at] = a;
        return;
    }
    if ((cool_regset_used + 1) * 4 > cool_regset_cap * 3) {
        cool_regset_grow_locked();
    }
    cool_regset_put(cool_regset, cool_regset_cap, a);
    cool_regset_used++;
}

#ifdef COOL_ASAN
/* Marks a block AddressSanitizer's heap is about to free. */
static void cool_regset_free_locked(void *p) {
    int64_t at = cool_regset_find_locked((uintptr_t)p);
    if (at < 0 || (cool_regset[at] & COOL_REGSET_FREED)) {
        return;
    }
    cool_regset[at] |= COOL_REGSET_FREED;
    cool_regset_freed++;
}
#endif

/* What the table knows of an address, with the heap lock held: 1 for a live block,
   2 for one AddressSanitizer's heap freed, 0 for one the heap never made. */
static int cool_regset_state_locked(const void *p) {
    int64_t at = cool_regset_find_locked((uintptr_t)p);
    if (at < 0) {
        return 0;
    }
    return (cool_regset[at] & COOL_REGSET_FREED) ? 2 : 1;
}

#endif

/* Appends a freshly minted payload and its capacity with the heap lock held.
   Growth failure is out of memory, fatal, since dropping an entry would under
   root the collector and free a still reachable block. The fault unlocks the heap
   lock first; a grown array that was kept holds every entry, so the registry is
   whole for the fault hook. */
static void cool_reg_add_locked(void *p, int64_t room) {
    if (cool_reg_n == cool_reg_cap) {
        int64_t ncap = cool_reg_cap ? cool_reg_cap * 2 : 128;
        void **np = realloc(cool_reg_ptr, (size_t)ncap * sizeof(void *));
        if (np) {
            cool_reg_ptr = np;
        }
        int64_t *nr = realloc(cool_reg_room, (size_t)ncap * sizeof(int64_t));
        if (nr) {
            cool_reg_room = nr;
        }
        if (!np || !nr) {
            pthread_mutex_unlock(&cool_heap_lock);
            cool_fault(COOL_F_OOM, NULL, "out of memory");
        }
        cool_reg_cap = ncap;
    }
    cool_reg_ptr[cool_reg_n] = p;
    cool_reg_room[cool_reg_n] = room;
#ifdef COOL_ASAN
    *COOL_GEN_SLOT_WORD(p) = cool_reg_n;
#endif
    cool_reg_n++;
#ifdef COOL_REG_VERIFY
    cool_regset_add_locked(p);
#endif
}

#ifdef COOL_ASAN
/* Removes a block's entry with the heap lock held, by moving the last entry into
   its slot and rewriting the moved block's slot word, so a removal is constant
   time. An entry that does not name the block is the heap's own bookkeeping gone
   wrong, never something a program did, and is fatal by name rather than a
   registry that silently drops a live root. Answers 1 for such an entry, before
   any write, so the caller unlocks its locks and faults; 0 once the entry is
   removed. */
static int cool_reg_del_locked(void *p) {
    int64_t i = *COOL_GEN_SLOT_WORD(p);
    int64_t last = cool_reg_n - 1;
    if (i < 0 || i > last || cool_reg_ptr[i] != p) {
        return 1;
    }
    if (i != last) {
        cool_reg_ptr[i] = cool_reg_ptr[last];
        cool_reg_room[i] = cool_reg_room[last];
        *COOL_GEN_SLOT_WORD(cool_reg_ptr[i]) = i;
    }
    cool_reg_n = last;
    cool_regset_free_locked(p);
    return 0;
}
#endif

/* The byte count the collector scans in a live block: the size its current
   tenant asked for, read from the header under the heap lock, since a block
   reused by a larger request in its class holds live words past the size it was
   minted at. The capacity bounds it, so a scribbled header can never widen the
   scan past the block, and a size the header cannot hold reads as the whole
   capacity, over retaining rather than dropping a root. */
static int64_t cool_reg_scan_len_locked(void *p, int64_t room) {
    // A leaked block keeps its size under the static bit and stays a root
    int64_t size = *COOL_GEN_SIZE_WORD(p) & ~COOL_GEN_STATIC_TAG;
    if (size < 0 || size > room) {
        return room;
    }
    return size;
}

/* Copies the live registry for the collector. Allocates both arrays, which the
   caller frees, and returns the count. Taken under the heap lock so the copy is
   consistent, then released before the collector scans it. */
int64_t cool_gen_registry_snapshot(void ***ptrs, int64_t **sizes) {
    pthread_mutex_lock(&cool_heap_lock);
    int64_t n = cool_reg_n;
    void **pp = malloc((size_t)(n > 0 ? n : 1) * sizeof(void *));
    int64_t *ss = malloc((size_t)(n > 0 ? n : 1) * sizeof(int64_t));
    if (!pp || !ss) {
        // A short snapshot would drop roots and let the collector sweep a block
        // still reachable through a generational block, so an incomplete
        // snapshot is fatal rather than an empty root set the sweep proceeds on.
        free(pp);
        free(ss);
        pthread_mutex_unlock(&cool_heap_lock);
        cool_fault(COOL_F_OOM, NULL, "out of memory");
    }
    // A parked block is not a root: its payload is whatever the program left
    // there before the free, and scanning it would mint references out of dead
    // bytes. The parked bit and the size word are set and cleared under this
    // same lock, so the live set and the lengths the copy names are the ones at
    // the moment of the copy.
    int64_t m = 0;
    for (int64_t i = 0; i < n; i++) {
        void *p = cool_reg_ptr[i];
        if (*COOL_GEN_SIZE_WORD(p) & COOL_GEN_FREED_TAG) {
            continue;
        }
        pp[m] = p;
        ss[m] = cool_reg_scan_len_locked(p, cool_reg_room[i]);
        m++;
    }
    pthread_mutex_unlock(&cool_heap_lock);
    *ptrs = pp;
    *sizes = ss;
    return m;
}

