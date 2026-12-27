/* The atomic counter's block, included by runtime.c after the free paths. Not a
   standalone header: it reads the heap lock, the header layout, the class lists, and
   the counters from the file that includes it.

   An atomic is a block of the generational heap, eight bytes behind the ordinary
   header, so the gauge counts it and a --heap-sites build names where a leaked one
   was made. It differs from other blocks in two ways, both so that the handle's own
   generation, see handle_tag.h, can be tested for the life of the process. It parks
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
    __atomic_store_n(p, v, __ATOMIC_SEQ_CST);
    return cool_tag_make(p, __atomic_load_n(COOL_GEN_GEN_WORD(p), __ATOMIC_SEQ_CST));
}

#ifdef COOL_HANDLE_TAGGED

/* The free of a handle that carries a generation, which is how std's atomic_free, a
   free of the handle's own word, reaches the heap. A generation other than the
   block's is a second free, through this handle or a copy of it, whatever the block
   holds now. The other tagged handles are not the heap's to free. Every fault here
   comes before any write to the block. */
static void cool_atomic_free_at(void *h, const char *loc) {
    void *p = cool_tag_ptr(h);
    // A handle's word moved off the boundary has the atomic's own value, or part of
    // it, where the header would be, so no header word is read there
    if ((uintptr_t)p % COOL_PAYLOAD_ALIGN != 0) {
        cool_interior_free_fault(loc);
    }
    int64_t *hdr = COOL_GEN_SIZE_WORD(p);
    pthread_mutex_lock(&cool_heap_lock);
    int64_t size = *hdr;
    if (size < 0) {
        pthread_mutex_unlock(&cool_heap_lock);
        cool_fault(COOL_F_BAD_FREE, loc, "free of a channel, mutex, or condvar handle; use its own free function");
    }
    int64_t gen = cool_tag_of(h);
    if (__atomic_load_n(COOL_GEN_GEN_WORD(p), __ATOMIC_SEQ_CST) != gen) {
        pthread_mutex_unlock(&cool_heap_lock);
        cool_fault(COOL_F_DOUBLE_FREE, loc, "double free");
    }
    cool_heap_blocks -= 1;
    cool_heap_bytes -= size;
    __atomic_store_n(COOL_GEN_GEN_WORD(p), gen + 1, __ATOMIC_SEQ_CST);
    *hdr = size | COOL_GEN_FREED_TAG;
    cool_poison_fill(p, size, COOL_POISON_PARKED);
    // A block whose next generation no handle can carry is retired: still mapped, so
    // a stale handle still reads its generation, and on no list
    if (gen < COOL_TAG_MAX) {
        cool_gen_park_locked(p, COOL_ATOMIC_CLASS);
    }
    pthread_mutex_unlock(&cool_heap_lock);
}

#endif
