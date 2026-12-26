/* handle_tag.h: a one word handle that knows when its object is gone. A mutex, a
   condvar, a channel, and an atomic each reach dusk as one pointer sized word that
   copies freely, so a copy may outlive the object, and the object's memory may by
   then hold the next one of its kind. The word therefore carries the object's
   generation beside its address:

       bits 63 to 48   the generation the handle was made at, 1 to COOL_TAG_MAX
       bits 47 to 0    the address of the object

   A user space address fits the low 48 bits on x86_64 and aarch64. The object keeps
   its current generation in the word right in front of it, at address minus 8, where
   the generational heap keeps a block's, and its release moves that word on. An
   operation compares the two, so a handle whose object was released, or released and
   made again at the same address, no longer matches and is a fault by name rather
   than an operation on the next tenant. For that the word must stay readable for the
   life of the process: the memory of such an object never goes back to libc and is
   reused only for its own kind. An object released at COOL_TAG_MAX is retired, its
   memory kept and never handed out again, so no generation is ever used twice. That
   costs one object's memory in every COOL_TAG_MAX releases of one place.

   A word with no generation is one the runtime did not make: null, or an address a
   program put into the handle's field itself.

   On a 32 bit target the word has no room for a generation. cool_tag_make answers
   the bare address there and cool_tag_of 0, and cool_tag_is_current falls back to
   the sign of the generation word, which tells a released object from a live one but
   not one tenant from the next. */

#ifndef COOL_HANDLE_TAG_H
#define COOL_HANDLE_TAG_H

#include <stdint.h>

#include "cool_fault.h"

#if UINTPTR_MAX > 0xffffffffu
#define COOL_HANDLE_TAGGED 1
#define COOL_TAG_SHIFT 48
#define COOL_TAG_MAX ((int64_t)0xffff)
#else
#define COOL_TAG_MAX (INT64_MAX - 1)
#endif

/* The generation word of the object at p. */
#define COOL_TAG_GEN(p) ((int64_t *)((char *)(p) - 8))

/* The handle of the object at p, live at generation gen. An address past 48 bits,
   which no supported target's allocator hands out, is named rather than cut. */
static inline void *cool_tag_make(void *p, int64_t gen) {
#ifdef COOL_HANDLE_TAGGED
    if ((uintptr_t)p >> COOL_TAG_SHIFT) {
        cool_fault(COOL_F_INTERNAL, NULL, "internal error: an address past 48 bits cannot carry a handle's generation");
    }
    return (void *)((uintptr_t)p | ((uintptr_t)gen << COOL_TAG_SHIFT));
#else
    (void)gen;
    return p;
#endif
}

/* The address of the object h names, whatever its generation. */
static inline void *cool_tag_ptr(const void *h) {
#ifdef COOL_HANDLE_TAGGED
    return (void *)((uintptr_t)h & (((uintptr_t)1 << COOL_TAG_SHIFT) - 1));
#else
    return (void *)h;
#endif
}

/* The generation h was made at, 0 for a word the runtime did not make. */
static inline int64_t cool_tag_of(const void *h) {
#ifdef COOL_HANDLE_TAGGED
    return (int64_t)((uintptr_t)h >> COOL_TAG_SHIFT);
#else
    (void)h;
    return 0;
#endif
}

/* Whether h names the object that holds its address now. Good for the moment of the
   read only, unless the caller holds what a release of the object must take. */
static inline int cool_tag_is_current(const void *h) {
    int64_t gen = __atomic_load_n(COOL_TAG_GEN(cool_tag_ptr(h)), __ATOMIC_SEQ_CST);
#ifdef COOL_HANDLE_TAGGED
    return gen == cool_tag_of(h);
#else
    return gen > 0;
#endif
}

#endif
