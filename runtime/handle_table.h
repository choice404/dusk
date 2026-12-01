/* handle_table.h: the tables behind the runtime's opaque handles. A resource a
   program holds, a signal descriptor and the like, lives in a C table and reaches
   dusk as one int64: the slot index in the low 32 bits and the slot's generation in
   the high 32. Every release bumps the generation, so a handle that was released,
   or a copy of one, names no entry from then on and answers an error, never the
   next tenant of its slot. A handle is never 0 and never negative: generations run
   from 1 to COOL_HT_GEN_MAX, 0 is the zeroed struct a failed opener hands back, and
   a negative value is left for the error codes the openers return.

   A table is a static object of the source that owns the resource:

       static cool_htab cool_sigfd_tab = COOL_HTAB_INIT(cool_sigfd_entry);

   and every access holds its mutex. The _locked helpers take the lock as held, and
   a pointer cool_ht_get_locked answers is good only until the lock is released,
   since a later add may move the entries. A slot whose generation reaches the
   maximum is retired rather than reused. Each helper is static inline, so no
   symbol leaves the including source. */

#ifndef COOL_HANDLE_TABLE_H
#define COOL_HANDLE_TABLE_H

#include <pthread.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define COOL_HT_GEN_MAX 0x7fffffffu
#define COOL_HT_SLOT_MAX 0x40000000u

typedef struct cool_htab {
    pthread_mutex_t mu;
    size_t isize;        /* the entry type's size, the bytes an add copies */
    size_t esize;        /* the stride between entries, isize rounded up to 16 */
    uint32_t cap;        /* slots allocated */
    uint32_t top;        /* slots ever handed out */
    uint32_t free_head;  /* the first released slot plus one, 0 for none */
    uint32_t *gen;       /* each slot's generation */
    uint32_t *next;      /* the released list, each link a slot plus one */
    unsigned char *live; /* 1 while the slot holds an entry */
    unsigned char *data; /* cap entries, esize bytes apart */
} cool_htab;

#define COOL_HTAB_INIT(entry_type)                                         \
    { PTHREAD_MUTEX_INITIALIZER, sizeof(entry_type),                       \
      ((sizeof(entry_type) + 15) / 16) * 16, 0, 0, 0, NULL, NULL, NULL, NULL }

static inline void cool_ht_lock(cool_htab *t) {
    pthread_mutex_lock(&t->mu);
}

static inline void cool_ht_unlock(cool_htab *t) {
    pthread_mutex_unlock(&t->mu);
}

/* Makes room for one more slot. 0 on success; -1 when memory or the slot limit
   runs out, the table still whole, since each array realloc'd so far is only
   larger and the capacity moves only once all four are. */
static inline int cool_ht_grow_locked(cool_htab *t) {
    if (t->top < t->cap) {
        return 0;
    }
    if (t->cap >= COOL_HT_SLOT_MAX) {
        return -1;
    }
    uint32_t ncap = t->cap ? t->cap * 2 : 16;
    uint32_t *gen = realloc(t->gen, (size_t)ncap * sizeof(uint32_t));
    if (!gen) {
        return -1;
    }
    t->gen = gen;
    uint32_t *next = realloc(t->next, (size_t)ncap * sizeof(uint32_t));
    if (!next) {
        return -1;
    }
    t->next = next;
    unsigned char *live = realloc(t->live, (size_t)ncap);
    if (!live) {
        return -1;
    }
    t->live = live;
    unsigned char *data = realloc(t->data, (size_t)ncap * t->esize);
    if (!data) {
        return -1;
    }
    t->data = data;
    for (uint32_t i = t->cap; i < ncap; i++) {
        t->gen[i] = 0;
        t->next[i] = 0;
        t->live[i] = 0;
    }
    t->cap = ncap;
    return 0;
}

/* Adds a copy of *entry and answers its handle, or 0 when the table cannot grow. */
static inline int64_t cool_ht_add_locked(cool_htab *t, const void *entry) {
    uint32_t i;
    if (t->free_head) {
        i = t->free_head - 1;
        t->free_head = t->next[i];
    } else {
        if (cool_ht_grow_locked(t) != 0) {
            return 0;
        }
        i = t->top++;
    }
    t->gen[i] += 1;
    t->live[i] = 1;
    unsigned char *slot = t->data + (size_t)i * t->esize;
    memset(slot, 0, t->esize);
    memcpy(slot, entry, t->isize);
    return (int64_t)(((uint64_t)t->gen[i] << 32) | (uint64_t)i);
}

/* The entry h names, or null for a handle that was released, never issued, or is
   no handle at all. */
static inline void *cool_ht_get_locked(cool_htab *t, int64_t h) {
    if (h <= 0) {
        return NULL;
    }
    uint32_t i = (uint32_t)((uint64_t)h & 0xffffffffu);
    uint32_t g = (uint32_t)((uint64_t)h >> 32);
    if (i >= t->top || !t->live[i] || t->gen[i] != g) {
        return NULL;
    }
    return t->data + (size_t)i * t->esize;
}

/* Releases the entry h names; a handle that names none is a no op, so a second
   release, through any copy of the handle, does nothing. */
static inline void cool_ht_drop_locked(cool_htab *t, int64_t h) {
    unsigned char *slot = cool_ht_get_locked(t, h);
    if (!slot) {
        return;
    }
    uint32_t i = (uint32_t)((uint64_t)h & 0xffffffffu);
    t->live[i] = 0;
    memset(slot, 0, t->esize);
    if (t->gen[i] >= COOL_HT_GEN_MAX) {
        return;
    }
    t->next[i] = t->free_head;
    t->free_head = i + 1;
}

/* The number of slots ever handed out, the bound of a walk over the table. */
static inline uint32_t cool_ht_slots_locked(cool_htab *t) {
    return t->top;
}

/* The handle of slot i while it holds an entry, else 0, for a walk over every
   live entry, a sweep that reaps or closes them among them. */
static inline int64_t cool_ht_handle_at_locked(cool_htab *t, uint32_t i) {
    if (i >= t->top || !t->live[i]) {
        return 0;
    }
    return (int64_t)(((uint64_t)t->gen[i] << 32) | (uint64_t)i);
}

#endif
