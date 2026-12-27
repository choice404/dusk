/* handle_slots.h: the slots behind a mutex, a condvar, and a channel. A slot is the
   object plus a header that ends in its name, so a handle, see handle_tag.h, can be
   held to it for the life of the process: a slot's memory never goes back to libc and
   is reused only for its own kind, and each tenancy has a generation no other tenancy
   of that slot ever has.

   A pool is a static object of the source that owns the kind:

       static cool_slots cool_mutex_slots = COOL_SLOTS_INIT(pthread_mutex_t, COOL_KIND_MUTEX);

   cool_slot_take answers an object to make a handle of, cool_slot_end moves its
   generation on, from which moment no handle to it matches, and cool_slot_give parks
   it for the next take. The last two are apart so that an object something still
   works in, a channel a helper thread has yet to leave, can end at its free and park
   later. The name's released bit is set from the end until the next take, so a parked
   slot matches no handle, on a target whose handles carry no generation too.

   mark sits where a generational block keeps its size and is negative, which no size
   is, so a slot's address that reached the heap's free without its generation would
   never be handed out as a block. A free of a slot's handle is caught by its kind, see
   cool_atomic_free_at.

   Lock order: a pool's lock is a leaf, taken for a push or a pop only, under no lock
   but the caller's own object's.

   A fork may copy a pool's lock while another thread holds it, and the copy is then held
   for good. Nothing here resets it, since no child the runtime makes reaches a pool: its
   one fork is the spawn core's, whose child makes raw system calls alone until its
   execve, see process_child.h. A program that forks through a binding of its own has the
   rule every threaded C program has, only async signal safe calls until the exec, and an
   operation on a handle is none. */

#ifndef COOL_HANDLE_SLOTS_H
#define COOL_HANDLE_SLOTS_H

#include <pthread.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

#include "handle_tag.h"

typedef struct cool_slot {
    union {
        struct cool_slot *next; /* the parked list's link */
        int64_t pad[2];
    } link;
    int64_t mark;
    int64_t name;
} cool_slot;

_Static_assert(sizeof(cool_slot) == 32, "a slot's header keeps the object on a sixteen byte boundary");
_Static_assert(offsetof(cool_slot, name) == sizeof(cool_slot) - 8, "a slot's name sits right in front of the object");

typedef struct {
    pthread_mutex_t mu;
    cool_slot *parked;
    int64_t made; /* how many slots the pool has had of malloc */
    size_t size;
    int64_t kind;
} cool_slots;

#define COOL_SLOTS_INIT(type, kind) { PTHREAD_MUTEX_INITIALIZER, NULL, 0, sizeof(type), kind }

#define COOL_SLOT_MARK INT64_MIN

/* The slot of the object at p. */
static inline cool_slot *cool_slot_of(void *p) {
    return (cool_slot *)p - 1;
}

/* An object for a new tenant, parked before or fresh from malloc, or null when malloc
   has none. *isFresh says it was never used, so a kind that keeps its locks for the
   life of the slot knows when to make them. */
static inline void *cool_slot_take(cool_slots *s, int *isFresh) {
    pthread_mutex_lock(&s->mu);
    cool_slot *slot = s->parked;
    int64_t nth = s->made;
    if (slot) {
        s->parked = slot->link.next;
    } else {
        s->made++;
    }
    pthread_mutex_unlock(&s->mu);
    *isFresh = slot == NULL;
    if (slot) {
        __atomic_store_n(&slot->name, cool_name_taken(__atomic_load_n(&slot->name, __ATOMIC_SEQ_CST)), __ATOMIC_SEQ_CST);
        return slot + 1;
    }
    slot = malloc(sizeof(cool_slot) + s->size);
    if (!slot) {
        return NULL;
    }
    slot->link.next = NULL;
    slot->mark = COOL_SLOT_MARK;
    __atomic_store_n(&slot->name, cool_tag_name(slot + 1, cool_tag_first(nth), s->kind), __ATOMIC_SEQ_CST);
    return slot + 1;
}

/* The handle of the object at p, for the tenant that just took it. */
static inline void *cool_slot_handle(void *p) {
    return cool_name_handle(__atomic_load_n(&cool_slot_of(p)->name, __ATOMIC_SEQ_CST));
}

/* Ends the tenancy h names, in a pool of h's kind. 1 when this call ended it, 0 when h
   was stale already, so of two releases that race exactly one wins. */
static inline int cool_slot_end(cool_slots *s, const void *h) {
    int64_t *name = COOL_TAG_NAME(cool_tag_ptr(h));
#ifdef COOL_HANDLE_TAGGED
    int64_t was = (int64_t)((uintptr_t)h | (uintptr_t)s->kind);
#else
    int64_t was = __atomic_load_n(name, __ATOMIC_SEQ_CST);
    if (!cool_tag_is_current(h, s->kind)) {
        return 0;
    }
#endif
    return __atomic_compare_exchange_n(name, &was, cool_name_released(was), 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
}

/* Parks an object whose tenancy ended, for the next take. One whose next generation
   no handle can carry is retired instead: on no list, and still mapped, so a stale
   handle still reads its generation. */
static inline void cool_slot_give(cool_slots *s, void *p) {
    cool_slot *slot = cool_slot_of(p);
    if (cool_name_is_retired(__atomic_load_n(&slot->name, __ATOMIC_SEQ_CST))) {
        return;
    }
    pthread_mutex_lock(&s->mu);
    slot->link.next = s->parked;
    s->parked = slot;
    pthread_mutex_unlock(&s->mu);
}

#endif
