/* The atomic counter's block, included by runtime.c after the free paths. Not a
   standalone header: it reads the heap lock, the header layout, the class lists, and
   the counters from the file that includes it.

   An atomic is a block of the generational heap, eight bytes behind the ordinary
   header, so the gauge counts it and a --heap-sites build names where a leaked one
   was made. The header's generation word holds the atomic's name, its address, its
   generation, and its kind, see handle_tag.h. It differs from other blocks in two ways
   more, both so that the name can be tested for the life of the process. It parks
   on a class list of its own, COOL_ATOMIC_CLASS, so only an atomic ever reuses it
   and no other allocation moves its generation, and under AddressSanitizer it stays
   on the parking path, as a future's record does, rather than going back to libc.
   So a load, a store, an add, or a swap through a handle whose atomic was freed is
   the same named fault in every build, and never an AddressSanitizer report.

   On a 32 bit target the handle carries no generation, so there an atomic is a block
   like any other and its free the ordinary one. */

/* Makes an atomic that holds v and answers its handle. */
void *cool_atomic_new(int64_t v) {
#ifdef COOL_HANDLE_TAGGED
    int64_t *p = (int64_t *)cool_gen_alloc_in((int64_t)sizeof(int64_t), COOL_ATOMIC_CLASS, 1);
#else
    int64_t *p = (int64_t *)cool_gen_alloc((int64_t)sizeof(int64_t));
#endif
    if (!p) {
        cool_fault(COOL_F_OOM, NULL, "out of memory");
    }
#ifdef COOL_HANDLE_TAGGED
    // Relaxed, since the store of the value orders it and no handle of this
    // generation is out yet; an older one mismatches before it and after it
    int64_t name = cool_name_taken(__atomic_load_n(COOL_TAG_NAME(p), __ATOMIC_RELAXED));
    __atomic_store_n(COOL_TAG_NAME(p), name, __ATOMIC_RELAXED);
    __atomic_store_n(p, v, __ATOMIC_SEQ_CST);
    return cool_name_handle(name);
#else
    __atomic_store_n(p, v, __ATOMIC_SEQ_CST);
    return p;
#endif
}

#ifdef COOL_HANDLE_TAGGED

/* Refuses a free of a word that carries a generation and is no live atomic's handle,
   by what sits at its address: an atomic released before, whatever the block holds now,
   is a second free; the other kinds have a free of their own; and an address no object
   starts at is the middle of a block. */
__attribute__((noreturn, noinline, cold)) static void cool_atomic_free_refuse(const void *h, const char *loc) {
    int64_t kind = cool_tag_kind(h);
    if (kind == 0) {
        cool_interior_free_fault(loc);
    }
    if (kind == COOL_KIND_ATOMIC) {
        cool_fault(COOL_F_DOUBLE_FREE, loc, "double free");
    }
    cool_fault(COOL_F_BAD_FREE, loc, "free of a channel, mutex, or condvar handle; use its own free function");
}

/* The free of a word that carries a generation, which is how std's atomic_free, a free
   of the handle's own word, reaches the heap. The payload boundary comes before the
   name, since off it the word in front is the program's own data, and the name comes
   before the size word, which only an atomic's name says is there. Every fault here
   comes before any write to the block. */
static void cool_atomic_free_at(void *h, const char *loc) {
    void *p = cool_tag_ptr(h);
    if ((uintptr_t)p % COOL_PAYLOAD_ALIGN != 0) {
        cool_interior_free_fault(loc);
    }
    pthread_mutex_lock(&cool_heap_lock);
    if (!cool_tag_is_current(h, COOL_KIND_ATOMIC)) {
        pthread_mutex_unlock(&cool_heap_lock);
        cool_atomic_free_refuse(h, loc);
    }
    int64_t *hdr = COOL_GEN_SIZE_WORD(p);
    int64_t size = *hdr;
    cool_heap_blocks -= 1;
    cool_heap_bytes -= size;
    int64_t name = cool_name_released(__atomic_load_n(COOL_TAG_NAME(p), __ATOMIC_RELAXED));
    __atomic_store_n(COOL_TAG_NAME(p), name, __ATOMIC_SEQ_CST);
    *hdr = size | COOL_GEN_FREED_TAG;
    cool_poison_fill(p, size, COOL_POISON_PARKED);
    // A block whose next generation no handle can carry is retired: still mapped, so
    // a stale handle still reads its name, and on no list
    if (!cool_name_is_retired(name)) {
        cool_gen_park_locked(p, COOL_ATOMIC_CLASS);
    }
    pthread_mutex_unlock(&cool_heap_lock);
}

#endif
