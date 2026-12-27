/* handle_tag.h: a one word handle that knows what it names and when that is gone. A mutex, a
   condvar, a channel, and an atomic each reach dusk as one pointer sized word that
   copies freely, so a copy may outlive the object, and the object's memory may by
   then hold the next one of its kind. The word therefore carries the object's
   generation beside its address:

       bits 63 to 48   the generation the handle was made at, 1 to COOL_TAG_MAX
       bits 47 to 0    the address of the object

   A user space address fits the low 48 bits on x86_64 and aarch64. The object keeps
   its name in the word right in front of it, at address minus 8, where the generational
   heap keeps a block's generation. The name is the handle that is good for the object
   now, with the four bits an object's address leaves zero put to use:

       bit 3           set from the object's release until its next tenant
       bits 2 to 0     the kind of the object, one of the COOL_KIND values

   An operation compares its handle and its kind with the name, one load and one
   compare. A handle whose object was released, or released and made again at the same
   address, no longer matches and is a fault by name rather than an operation on the
   next tenant. Nor does a handle of another kind, or one a program moved with ptr_add:
   the name holds the object's own address, so no other address has one in front of it,
   whatever value of the program's sits there instead. A program that writes such a word
   itself is outside of this, as one that writes a block's header is.

   For that the name must stay readable for the life of the process: the memory of such
   an object never goes back to libc and is reused only for its own kind. An object
   released at COOL_TAG_MAX is retired, its memory kept and never handed out again, so
   no generation is ever used twice. That costs one object's memory in every
   COOL_TAG_MAX releases of one place.

   Objects of one kind made in a row start at different generations, see cool_tag_first,
   so a handle moved onto its neighbor reads as a stale handle to that one. Moved onto
   an object of its kind that has the same generation it is that object's handle, bit for
   bit, and nothing can tell the two apart.

   A word with no generation is one the runtime did not make: null, or an address a
   program put into the handle's field itself.

   On a 32 bit target the word has no room for a generation. cool_tag_of answers 0 there
   and the compare leaves the generation out, which tells a released object from a live
   one, and one kind from another, but not one tenant from the next. */

#ifndef COOL_HANDLE_TAG_H
#define COOL_HANDLE_TAG_H

#include <stddef.h>
#include <stdint.h>

#include "cool_fault.h"

#include "sanitized.h"

#if UINTPTR_MAX > 0xffffffffu
#define COOL_HANDLE_TAGGED 1
#endif

#define COOL_TAG_SHIFT 48
#define COOL_TAG_MAX ((int64_t)0xffff)
#define COOL_TAG_ADDR (((uint64_t)1 << COOL_TAG_SHIFT) - 1)

/* What a name says beside the handle. */
#define COOL_KIND_ATOMIC 1
#define COOL_KIND_MUTEX 2
#define COOL_KIND_CONDVAR 3
#define COOL_KIND_CHANNEL 4
#define COOL_KIND_BITS 7
#define COOL_NAME_RELEASED 8
#define COOL_NAME_LOW ((uint64_t)15)

/* The name of the object at p. */
#define COOL_TAG_NAME(p) ((int64_t *)((char *)(p) - 8))

/* The generation the first tenant of a fresh object starts at, for the n-th object of
   its kind. Objects made in a row often sit side by side, and this keeps 256 of them
   apart at the price of at most that many of one's COOL_TAG_MAX tenants. */
static inline int64_t cool_tag_first(int64_t n) {
    return 1 + (n & 255);
}

/* The name of the object of this kind at p, live at generation gen. An address past 48
   bits or off a sixteen byte boundary, which no supported target's allocator hands out,
   is named rather than cut. */
static inline int64_t cool_tag_name(void *p, int64_t gen, int64_t kind) {
    uint64_t at = (uint64_t)(uintptr_t)p;
    if ((at & ~COOL_TAG_ADDR) || (at & COOL_NAME_LOW)) {
        cool_fault(COOL_F_INTERNAL, NULL, "internal error: an object's address cannot carry a handle's generation and kind");
    }
    return (int64_t)(((uint64_t)gen << COOL_TAG_SHIFT) | at | (uint64_t)kind);
}

/* The handle a name is good for. A 32 bit target's is the address alone. */
static inline void *cool_name_handle(int64_t name) {
    return (void *)(uintptr_t)((uint64_t)name & ~COOL_NAME_LOW);
}

/* The name after a release: the next generation, and the released bit. Past the last
   generation it is 0, which no handle carries, see cool_name_is_retired. */
static inline int64_t cool_name_released(int64_t name) {
    return (int64_t)(((uint64_t)name + ((uint64_t)1 << COOL_TAG_SHIFT)) | COOL_NAME_RELEASED);
}

/* The name of a released object's next tenant. */
static inline int64_t cool_name_taken(int64_t name) {
    return name & ~(int64_t)COOL_NAME_RELEASED;
}

/* Whether a released object has had its last tenant. */
static inline int cool_name_is_retired(int64_t name) {
    return ((uint64_t)name >> COOL_TAG_SHIFT) == 0;
}

/* The address of the object h names, whatever its generation. */
static inline void *cool_tag_ptr(const void *h) {
#ifdef COOL_HANDLE_TAGGED
    return (void *)((uintptr_t)h & COOL_TAG_ADDR);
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

/* A sanitizer's allocator, asked what holds an address. */
#if defined(COOL_ASAN) || defined(COOL_TSAN)
#define COOL_TAG_ASKS_FIRST 1
const void *__sanitizer_get_allocated_begin(const void *p);
size_t __sanitizer_get_allocated_size(const void *p);
#endif

/* Whether the word in front of h's address can be read. A handle moved off its object
   may have a redzone there, a block libc has back, or nothing mapped, and a sanitizer
   would report the read in place of the fault, so in its builds the word is read only
   inside a live allocation. A plain build reads it as it stands, as a free of a raw
   pointer reads its header, so there a handle moved off the heap's pages altogether
   ends in a signal. */
static inline int cool_tag_is_readable(const void *h) {
#ifdef COOL_TAG_ASKS_FIRST
    const char *at = (const char *)COOL_TAG_NAME(cool_tag_ptr(h));
    const char *begin = __sanitizer_get_allocated_begin(at);
    // An address in a redzone answers the block beside it, on either side
    return begin && at >= begin && at + 8 <= begin + __sanitizer_get_allocated_size(begin) && (uintptr_t)at % 8 == 0;
#else
    (void)h;
    return 1;
#endif
}

/* Whether h names the object of this kind that holds its address now. Good for the
   moment of the read only, unless the caller holds what a release of the object must
   take. */
__attribute__((always_inline)) static inline int cool_tag_is_current(const void *h, int64_t kind) {
    if (!cool_tag_is_readable(h)) {
        return 0;
    }
    int64_t name = __atomic_load_n(COOL_TAG_NAME(cool_tag_ptr(h)), __ATOMIC_SEQ_CST);
#ifdef COOL_HANDLE_TAGGED
    return name == (int64_t)((uintptr_t)h | (uintptr_t)kind);
#else
    return ((uint64_t)name & COOL_TAG_ADDR) == ((uint64_t)(uintptr_t)h | (uint64_t)kind);
#endif
}

/* The kind of the object at h's address, live or released, or 0 when no object starts
   there. */
static inline int64_t cool_tag_kind(const void *h) {
    if (!cool_tag_is_readable(h)) {
        return 0;
    }
    uint64_t name = (uint64_t)__atomic_load_n(COOL_TAG_NAME(cool_tag_ptr(h)), __ATOMIC_SEQ_CST);
    uint64_t at = (uint64_t)(uintptr_t)cool_tag_ptr(h);
    if ((at & COOL_NAME_LOW) || (name & COOL_TAG_ADDR & ~COOL_NAME_LOW) != at) {
        return 0;
    }
    return (int64_t)(name & COOL_KIND_BITS);
}

#endif
