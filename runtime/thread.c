/* Threads for dusk, over pthreads. A spawned closure's environment is a heap
   block the spawner fills and the trampoline frees after the body returns, so
   the thread never touches the spawner's stack. The thread handle is a record
   in the generational heap holding the pthread_t, so a stale handle faults
   through the same dereference check every managed pointer uses, and join
   retires it, making a double join a deterministic fault. */
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "cool_fault.h"
#include "handle_slots.h"
#include "handle_tag.h"
#include "sanitized.h"
#include "thread_mask.h"

extern void *cool_handle_alloc(int64_t size);
extern void cool_handle_free(void *p);
extern int64_t cool_gen_retire_checked(void *p, int64_t gen, void *out, int64_t n);
extern void cool_loop_kick(void);
extern void *cool_future_new(int64_t elem_size);
extern int64_t cool_future_gen(void *f);
extern int64_t cool_future_complete_c(void *f, int64_t gen, void *elem, const char *msg);
extern int64_t cool_future_complete_if_running(void *f, int64_t gen, void *elem, const char *msg);

/* Gauges for the event loop's deadlock check: how many spawned threads are
   alive and how many accepted pool tasks have not finished. Each count drops
   only after its body has fully run, so a completion the body performed is
   visible before the count reaches zero, and the drop kicks the loop so a
   parked await re-evaluates whether anything can still complete its future. */
static int64_t cool_live_threads_n = 0;
static int64_t cool_pool_inflight_n = 0;

/* Spawned threads parked as the fault hook's waiter, at most one. The event loop's
   idle check leaves them out, since no completion can come out of fault_wait, while
   signal_block still counts them, since a parked waiter is alive with its mask open */
static int64_t cool_parked_waiters_n = 0;

/* Set on a thread spawn started, the only kind of thread the live gauge counts that
   may wait for a fault */
static __thread int cool_thread_is_spawned = 0;

int64_t cool_live_threads(void) {
    return __atomic_load_n(&cool_live_threads_n, __ATOMIC_SEQ_CST);
}

/* The main thread, noted before main runs. The gauge never counts main, so an owner
   on a spawned thread counts it apart */
static pthread_t cool_main_thread;
static int cool_main_known = 0;

/* One join parked in pthread_join, on the joiner's stack for the length of the join:
   who joins, whom, and whether the joiner is main or a thread the gauge counts. A
   pthread_t compares safely here, since a target is not reused until its join
   returns and a joiner is alive while its node is listed */
typedef struct cool_join_node {
    pthread_t joiner;
    pthread_t target;
    int is_main;
    int is_spawned;
    int is_blocked;     /* scratch for the idle check, under cool_join_mu */
    struct cool_join_node *next;
} cool_join_node;

static pthread_mutex_t cool_join_mu = PTHREAD_MUTEX_INITIALIZER;
static cool_join_node *cool_joins = NULL;

/* Marks the joins that wait, directly or through a chain of joins, on the calling
   thread, and answers how many of them the gauge counts and whether main is one */
static int64_t cool_joins_blocked_on_self(int *is_main_blocked) {
    pthread_t self = pthread_self();
    int64_t n = 0;
    *is_main_blocked = 0;
    pthread_mutex_lock(&cool_join_mu);
    for (cool_join_node *j = cool_joins; j; j = j->next) {
        j->is_blocked = 0;
    }
    int is_changed = 1;
    while (is_changed) {
        is_changed = 0;
        for (cool_join_node *j = cool_joins; j; j = j->next) {
            if (j->is_blocked) {
                continue;
            }
            int is_on_blocked = pthread_equal(j->target, self);
            for (cool_join_node *b = cool_joins; b && !is_on_blocked; b = b->next) {
                is_on_blocked = b->is_blocked && pthread_equal(b->joiner, j->target);
            }
            if (is_on_blocked) {
                j->is_blocked = 1;
                is_changed = 1;
                n += j->is_spawned;
                *is_main_blocked |= j->is_main;
            }
        }
    }
    pthread_mutex_unlock(&cool_join_mu);
    return n;
}

__attribute__((constructor)) static void cool_thread_note_main(void) {
    cool_main_thread = pthread_self();
    cool_main_known = 1;
}

/* The live threads that can still complete a future for the loop the calling thread
   owns: every one the gauge counts but a spawned thread parked in fault_wait. Only
   the loop's owner asks, parked in its own await, so it completes nothing.

   An owner on main counts the gauge as it stands; no spawned thread can join main.
   An owner on a spawned thread leaves itself out, and by the state of each other
   thread, where counted means it may still complete the future:
   - main running, in a channel or a sleep, or in fault_wait: counted, the gate
     cannot prove main will never complete, so an await waits rather than faults
   - main in a join of the owner, or of a thread whose join chain reaches the owner:
     not counted, it returns only after the owner's await has ended
   - main in a join of any other thread: counted, it runs again once that thread
     ends, and that thread's gauge drop wakes the owner before the join returns
   - main returned: the process is ending, nothing is asked
   - a spawned thread running: counted by the gauge
   - a spawned thread parked in fault_wait: left out by the parked count
   - a spawned thread joining the owner, directly or through a chain: left out
   - a spawned thread joining any other thread: counted, as main is
   - a pool worker: never in the gauge; cool_pool_inflight holds the gate open
     while its task runs, and its join, if any, only links a chain
   Each join start kicks the loop, so an owner already parked asks again. */
int64_t cool_idle_check_threads(void) {
    int64_t n = __atomic_load_n(&cool_live_threads_n, __ATOMIC_SEQ_CST) -
                __atomic_load_n(&cool_parked_waiters_n, __ATOMIC_SEQ_CST);
    if (!cool_thread_is_spawned) {
        return n;
    }
    int is_main_blocked = 0;
    int64_t blocked = cool_joins_blocked_on_self(&is_main_blocked);
    int64_t is_main_free = cool_main_known && !is_main_blocked;
    return n - 1 - blocked + is_main_free;
}

int64_t cool_pool_inflight(void) {
    return __atomic_load_n(&cool_pool_inflight_n, __ATOMIC_SEQ_CST);
}

/* Marks the calling thread parked in fault_wait (delta 1) or released from it
   (delta -1) and kicks the loop, so a parked await looks again. Only a spawned
   thread counts, since main and the threads the gauge leaves out were never in it,
   so the idle count never drops below the threads that can complete a future. */
void cool_fault_waiter_parked(int64_t delta) {
    if (!cool_thread_is_spawned) {
        return;
    }
    __atomic_fetch_add(&cool_parked_waiters_n, delta, __ATOMIC_SEQ_CST);
    cool_loop_kick();
}

typedef struct {
    void (*fn)(void *);
    void *env;
} cool_task;

static void *cool_thread_tramp(void *arg) {
    cool_task t = *(cool_task *)arg;
    free(arg);
    cool_thread_is_spawned = 1;
    t.fn(t.env);
    free(t.env);
    // Blocked before the count drops, so a signal_block that reads the count as zero
    // never meets this thread still alive with the program's mask open
    sigset_t done;
    cool_async_signals(&done);
    pthread_sigmask(SIG_BLOCK, &done, NULL);
    __atomic_fetch_sub(&cool_live_threads_n, 1, __ATOMIC_SEQ_CST);
    cool_loop_kick();
    return NULL;
}

/* The function a spawned or submitted body's word names. Codegen hands the entry a
   function symbol as a plain pointer; the copy reads it back as a function pointer
   without the object to function pointer cast ISO C leaves undefined. */
static void (*cool_body_fn(void *fn))(void *) {
    void (*body)(void *);
    memcpy(&body, &fn, sizeof body);
    return body;
}

/* A spawned or submitted body that is no function. Codegen hands these entries
   a function symbol, so this is a backstop: the call would happen here in C,
   where no dusk location is known, and it is reported by name rather than as a
   jump through address zero on another thread. */
static void cool_fnval_entry_check(void *fn) {
    if (fn) {
        return;
    }
    cool_fault(COOL_F_EMPTY_CALL, NULL, "call of an empty function value");
}

/* Runs an environment's glue, the function codegen hands a spawn or a submit that
   releases the owners the environment holds, on a path where the body that would
   have released them never runs. A null glue is the 1.x entry's environment, which
   owns nothing, so it does nothing. Called with no runtime lock held, since the
   glue is the program's code and frees through the heap. */
static void cool_env_glue_run(void *glue, void *env) {
    if (!glue || !env) {
        return;
    }
    cool_body_fn(glue)(env);
}

/* Spawns a thread running fn(env). Returns the handle record's data pointer,
   or NULL when the task allocation, the handle allocation, or pthread_create
   fails, in which case glue(env) runs and env is freed here, since the
   trampoline never runs. glue is the environment's release, or null for an
   environment that owns nothing. */
void *cool_thread_spawn_g(void *fn, void *env, void *glue) {
    cool_fnval_entry_check(fn);
    cool_task *task = malloc(sizeof(cool_task));
    if (!task) {
        cool_env_glue_run(glue, env);
        free(env);
        return NULL;
    }
    task->fn = cool_body_fn(fn);
    task->env = env;
    pthread_t *rec = (pthread_t *)cool_handle_alloc((int64_t)sizeof(pthread_t));
    if (!rec) {
        free(task);
        cool_env_glue_run(glue, env);
        free(env);
        return NULL;
    }
    // Raised before the create so the count can never dip below the number of
    // running bodies; a refused create takes it right back.
    __atomic_fetch_add(&cool_live_threads_n, 1, __ATOMIC_SEQ_CST);
    if (pthread_create(rec, NULL, cool_thread_tramp, task) != 0) {
        __atomic_fetch_sub(&cool_live_threads_n, 1, __ATOMIC_SEQ_CST);
        free(task);
        cool_handle_free(rec);
        cool_env_glue_run(glue, env);
        free(env);
        return NULL;
    }
    return rec;
}

/* The spawn with no environment glue, kept for IR that calls it by this name. */
void *cool_thread_spawn(void *fn, void *env) {
    return cool_thread_spawn_g(fn, env, NULL);
}

/* Joins the thread behind a handle record. The generation check and the
   record's retirement happen in one heap critical section, so a double join,
   even from two threads holding copies of the handle, faults deterministically
   instead of double parking the block. Returns 0 on success. */
int64_t cool_thread_join(void *rec, int64_t gen) {
    pthread_t t;
    if (cool_gen_retire_checked(rec, gen, &t, (int64_t)sizeof(pthread_t))) {
        return 1;
    }
    // Listed for the idle check while parked, and the loop asks again
    cool_join_node node = { pthread_self(), t, 0, cool_thread_is_spawned, 0, NULL };
    node.is_main = cool_main_known && pthread_equal(node.joiner, cool_main_thread);
    pthread_mutex_lock(&cool_join_mu);
    node.next = cool_joins;
    cool_joins = &node;
    pthread_mutex_unlock(&cool_join_mu);
    cool_loop_kick();
    int rc = pthread_join(t, NULL);
    pthread_mutex_lock(&cool_join_mu);
    cool_join_node **at = &cool_joins;
    while (*at != &node) {
        at = &(*at)->next;
    }
    *at = node.next;
    pthread_mutex_unlock(&cool_join_mu);
    return rc != 0 ? 1 : 0;
}

/* The spawn environment block. Aborts on exhaustion rather than handing back
   a null the capture stores would write through. */
void *cool_alloc_env(int64_t n) {
    void *p = malloc((size_t)n);
    if (!p) {
        cool_fault(COOL_F_OOM, NULL, "out of memory");
    }
    return p;
}

void cool_sleep_ms(int64_t ms) {
    struct timespec ts;
    ts.tv_sec = ms / 1000;
    ts.tv_nsec = (ms % 1000) * 1000000L;
    while (nanosleep(&ts, &ts) != 0 && errno == EINTR) {}
}

/* Refuses a handle that does not name a live object of the kind the operation wants.
   stale is the operation's sentence for one whose object was freed. A word that names
   no object of the kind, another kind's handle or one moved off its object, never was
   such a handle, and says so. h is not null. */
__attribute__((noreturn, noinline, cold)) static void cool_handle_refuse(const void *h, int64_t kind, const char *stale) {
    static const char *const never[] = {
        [COOL_KIND_ATOMIC] = "use of an atomic handle that is not an atomic",
        [COOL_KIND_MUTEX] = "use of a mutex handle that is not a mutex",
        [COOL_KIND_CONDVAR] = "use of a condvar handle that is not a condvar",
        [COOL_KIND_CHANNEL] = "use of a channel handle that is not a channel",
    };
    cool_fault(COOL_F_THREAD, NULL, "%s", cool_tag_kind(h) == kind ? stale : never[kind]);
}

/* Sequentially consistent int64 atomics, the only ordering 0.3.x offers. h is the
   handle cool_atomic_new answered, the word's address with the generation it was made
   at, see handle_tag.h and heap_atomic.h.

   The word outlives its atomic, parked or handed to the next one, so the name in front
   of it is always there to compare, and a handle whose atomic was freed faults whatever
   holds the word now, as does one that never was an atomic's: another kind's handle, or
   an atomic's moved off its word. An operation that changes nothing, a load or a swap
   that failed, compares after it has read the value, so a match says the value was
   this atomic's when it was read, however a free on another thread raced it.

   A write compares before it writes and never after. Another thread may see the write
   and free the atomic for it at once, the last drop of a shared count or a flag raised
   for a waiter, while the writer is still on its way out of the call, and a compare
   made there would fault a correct program. What that leaves is a write that races both
   a free and a new atomic in the same word, the program's own data race, which may land
   in the new one. */
__attribute__((noreturn, noinline, cold)) static void cool_atomic_refuse(const int64_t *h) {
    if (!h) {
        cool_fault(COOL_F_THREAD, NULL, "use of an atomic that was never made; make one with atomic_new");
    }
    cool_handle_refuse(h, COOL_KIND_ATOMIC, "use of a freed atomic");
}

/* Whether h names an atomic that is live now, one load and one compare. A handle that
   carries no generation is null, which names none, or a word the program put there
   itself, which is used as it stands. */
__attribute__((always_inline)) static inline int cool_atomic_is_live(const int64_t *h) {
    if (__builtin_expect(cool_tag_of(h) != 0, 1)) {
        return __builtin_expect(cool_tag_is_current(h, COOL_KIND_ATOMIC), 1);
    }
    return h != NULL;
}

int64_t cool_atomic_load(int64_t *h) {
#ifdef COOL_TAG_ASKS_FIRST
    // The word a moved handle names may be no memory to read, and a sanitizer would
    // report it in place of the fault, so its builds compare before the read too
    if (!cool_atomic_is_live(h)) {
        cool_atomic_refuse(h);
    }
#endif
    if (__builtin_expect(cool_tag_of(h) != 0, 1) || h) {
        int64_t v = __atomic_load_n((int64_t *)cool_tag_ptr(h), __ATOMIC_SEQ_CST);
        if (cool_atomic_is_live(h)) {
            return v;
        }
    }
    cool_atomic_refuse(h);
}

void cool_atomic_store(int64_t *h, int64_t v) {
    if (!cool_atomic_is_live(h)) {
        cool_atomic_refuse(h);
    }
    __atomic_store_n((int64_t *)cool_tag_ptr(h), v, __ATOMIC_SEQ_CST);
}

/* Adds d and returns the new value. */
int64_t cool_atomic_add(int64_t *h, int64_t d) {
    if (!cool_atomic_is_live(h)) {
        cool_atomic_refuse(h);
    }
    return __atomic_add_fetch((int64_t *)cool_tag_ptr(h), d, __ATOMIC_SEQ_CST);
}

/* Compare and swap. Returns 1 when the swap happened. One that failed is compared
   again, since it may have met the next atomic's value, and it wrote nothing another
   thread could have freed the atomic for. */
int64_t cool_atomic_cas(int64_t *h, int64_t expect, int64_t desired) {
    if (cool_atomic_is_live(h)) {
        if (__atomic_compare_exchange_n((int64_t *)cool_tag_ptr(h), &expect, desired, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) {
            return 1;
        }
        if (cool_atomic_is_live(h)) {
            return 0;
        }
    }
    cool_atomic_refuse(h);
}

/* Bounded channels as the textbook monitor: one mutex, two condition
   variables, a ring of cap * elem_size bytes, a closed flag, and a count of
   threads blocked inside a wait. The condvars run on CLOCK_MONOTONIC so the
   timed receive cannot be confused by a wall clock step.

   bridges counts the awaitable receives whose helper thread has not left the
   channel yet. The program can neither see nor join such a helper, so unlike a
   waiter it never makes a free fatal: the free marks the channel freed and closed
   and wakes the helpers, and the last one to leave releases the storage. The
   invariant, all under mu: a helper is counted from before its thread exists until
   its last touch of the channel, is_freed is set once, and the storage is released
   once, by the thread that leaves is_freed set with bridges at zero, the free
   itself or the last helper out. mu is taken under no other runtime lock and no
   lock is taken under it.

   A channel is a slot of a pool, see handle_slots.h, and the handle dusk holds carries
   the slot's generation, which moves on under mu at the free. Every operation compares
   before it takes mu, since only a channel has one, and again once it holds it and
   before it reads anything else, so a handle to a freed channel faults whatever the
   slot holds now and however the free raced it. mu and the two condition
   variables are made with the slot and last as long as it does, so there is always a
   lock to take; a helper works on the slot itself, which no new channel is given until
   the last one has left. */
typedef struct {
    pthread_mutex_t mu;
    pthread_cond_t not_full;
    pthread_cond_t not_empty;
    char *buf;
    int64_t elem_size;
    int64_t cap;
    int64_t len;
    int64_t head;
    int64_t waiters;
    int64_t bridges;
    int closed;
    int is_freed;
} cool_chan;

/* A fault of the thread layer, of class cls: a misuse of a thread, a channel, a
   mutex, a condvar, or the pool, or memory running out. A site under a lock it
   holds unlocks it first. */
__attribute__((noreturn)) static void cool_thread_fatal(int cls, const char *text) {
    cool_fault(cls, NULL, "%s", text);
}

static cool_slots cool_chan_slots = COOL_SLOTS_INIT(cool_chan, COOL_KIND_CHANNEL);

/* The channel h names, with its lock held. stale is the sentence for a handle whose
   channel was freed. */
static cool_chan *cool_chan_enter(void *h, const char *stale) {
    if (!h) {
        cool_thread_fatal(COOL_F_THREAD, "use of a channel that was never made; make one with chan_new");
    }
    if (!cool_tag_is_current(h, COOL_KIND_CHANNEL)) {
        cool_handle_refuse(h, COOL_KIND_CHANNEL, stale);
    }
    cool_chan *c = (cool_chan *)cool_tag_ptr(h);
    pthread_mutex_lock(&c->mu);
    if (!cool_tag_is_current(h, COOL_KIND_CHANNEL)) {
        pthread_mutex_unlock(&c->mu);
        cool_thread_fatal(COOL_F_THREAD, stale);
    }
    return c;
}

/* The entry of every operation but the free. */
static cool_chan *cool_chan_use(void *h) {
    return cool_chan_enter(h, "use of a freed channel");
}

/* The lock and the condition variables of a fresh slot, on the monotonic clock. */
static void cool_chan_init_sync(cool_chan *c) {
    pthread_condattr_t ca;
    if (pthread_mutex_init(&c->mu, NULL) != 0 || pthread_condattr_init(&ca) != 0
        || pthread_condattr_setclock(&ca, CLOCK_MONOTONIC) != 0
        || pthread_cond_init(&c->not_full, &ca) != 0
        || pthread_cond_init(&c->not_empty, &ca) != 0) {
        cool_thread_fatal(COOL_F_THREAD, "channel init failed");
    }
    pthread_condattr_destroy(&ca);
}

/* Creates a bounded channel. Exhaustion and a bad capacity are fatal, the
   same contract as the allocator, because a channel that cannot exist has no
   error path a fresh program could act on. */
void *cool_chan_new(int64_t elem_size, int64_t cap) {
    if (elem_size < 1) {
        cool_thread_fatal(COOL_F_THREAD, "channel element size must be at least 1");
    }
    if (cap < 1) {
        cool_thread_fatal(COOL_F_THREAD, "channel capacity must be at least 1");
    }
    if (cap > INT64_MAX / elem_size) {
        cool_thread_fatal(COOL_F_OOM, "out of memory");
    }
    char *buf = malloc((size_t)(cap * elem_size));
    if (!buf) {
        cool_thread_fatal(COOL_F_OOM, "out of memory");
    }
    int isFresh = 0;
    cool_chan *c = (cool_chan *)cool_slot_take(&cool_chan_slots, &isFresh);
    if (!c) {
        free(buf);
        cool_thread_fatal(COOL_F_OOM, "out of memory");
    }
    if (isFresh) {
        cool_chan_init_sync(c);
    }
    c->buf = buf;
    c->elem_size = elem_size;
    c->cap = cap;
    c->len = 0;
    c->head = 0;
    c->waiters = 0;
    c->bridges = 0;
    c->closed = 0;
    c->is_freed = 0;
    return cool_slot_handle(c);
}

/* Copies elem_size bytes in, blocking while the ring is full. Returns 0 on
   success and 1 when the channel is closed, whether it was closed before the
   call or while this sender slept. */
int64_t cool_chan_send(void *ch, void *elem) {
    cool_chan *c = cool_chan_use(ch);
    while (c->len == c->cap && !c->closed) {
        c->waiters++;
        pthread_cond_wait(&c->not_full, &c->mu);
        c->waiters--;
    }
    if (c->closed) {
        pthread_mutex_unlock(&c->mu);
        return 1;
    }
    int64_t slot = (c->head + c->len) % c->cap;
    memcpy(c->buf + slot * c->elem_size, elem, (size_t)c->elem_size);
    c->len++;
    pthread_cond_signal(&c->not_empty);
    pthread_mutex_unlock(&c->mu);
    return 0;
}

/* Copies the oldest element out, blocking while the ring is empty. Returns 0
   on success and 1 when the channel is closed and drained, in which case the
   out buffer is zeroed so the caller never reads stale bytes. */
int64_t cool_chan_recv(void *ch, void *out) {
    cool_chan *c = cool_chan_use(ch);
    while (c->len == 0 && !c->closed) {
        c->waiters++;
        pthread_cond_wait(&c->not_empty, &c->mu);
        c->waiters--;
    }
    if (c->len == 0) {
        memset(out, 0, (size_t)c->elem_size);
        pthread_mutex_unlock(&c->mu);
        return 1;
    }
    memcpy(out, c->buf + c->head * c->elem_size, (size_t)c->elem_size);
    c->head = (c->head + 1) % c->cap;
    c->len--;
    pthread_cond_signal(&c->not_full);
    pthread_mutex_unlock(&c->mu);
    return 0;
}

/* Non blocking send. Returns 0 on success, 1 when the channel is closed, and
   2 when the ring is full, without ever sleeping. */
int64_t cool_chan_try_send(void *ch, void *elem) {
    cool_chan *c = cool_chan_use(ch);
    if (c->closed) {
        pthread_mutex_unlock(&c->mu);
        return 1;
    }
    if (c->len == c->cap) {
        pthread_mutex_unlock(&c->mu);
        return 2;
    }
    int64_t slot = (c->head + c->len) % c->cap;
    memcpy(c->buf + slot * c->elem_size, elem, (size_t)c->elem_size);
    c->len++;
    pthread_cond_signal(&c->not_empty);
    pthread_mutex_unlock(&c->mu);
    return 0;
}

/* Non blocking receive. Returns 0 on success, 1 when the channel is closed
   and drained, and 2 when it is merely empty, zeroing the out buffer on both
   non success paths so the caller never reads stale bytes. */
int64_t cool_chan_try_recv(void *ch, void *out) {
    cool_chan *c = cool_chan_use(ch);
    if (c->len == 0) {
        int64_t rc = c->closed ? 1 : 2;
        memset(out, 0, (size_t)c->elem_size);
        pthread_mutex_unlock(&c->mu);
        return rc;
    }
    memcpy(out, c->buf + c->head * c->elem_size, (size_t)c->elem_size);
    c->head = (c->head + 1) % c->cap;
    c->len--;
    pthread_cond_signal(&c->not_full);
    pthread_mutex_unlock(&c->mu);
    return 0;
}

/* Receive with a deadline. Blocks up to ms milliseconds against the same
   monotonic clock the condvars were created on, so a wall clock step cannot
   stretch or shrink the wait. Returns 0 on success, 1 when closed and
   drained, 2 on timeout, zeroing the out buffer on both failure paths. */
int64_t cool_chan_recv_timeout(void *ch, void *out, int64_t ms) {
    if (ms < 0) {
        ms = 0;
    }
    struct timespec deadline;
    clock_gettime(CLOCK_MONOTONIC, &deadline);
    deadline.tv_sec += ms / 1000;
    deadline.tv_nsec += (ms % 1000) * 1000000L;
    if (deadline.tv_nsec >= 1000000000L) {
        deadline.tv_sec += 1;
        deadline.tv_nsec -= 1000000000L;
    }
    cool_chan *c = cool_chan_use(ch);
    while (c->len == 0 && !c->closed) {
        c->waiters++;
        int rc = pthread_cond_timedwait(&c->not_empty, &c->mu, &deadline);
        c->waiters--;
        if (rc == ETIMEDOUT && c->len == 0 && !c->closed) {
            memset(out, 0, (size_t)c->elem_size);
            pthread_mutex_unlock(&c->mu);
            return 2;
        }
    }
    if (c->len == 0) {
        memset(out, 0, (size_t)c->elem_size);
        pthread_mutex_unlock(&c->mu);
        return 1;
    }
    memcpy(out, c->buf + c->head * c->elem_size, (size_t)c->elem_size);
    c->head = (c->head + 1) % c->cap;
    c->len--;
    pthread_cond_signal(&c->not_full);
    pthread_mutex_unlock(&c->mu);
    return 0;
}

/* Closes the channel and wakes every blocked sender and receiver. Idempotent,
   so racing closers are harmless. Buffered elements stay receivable. */
void cool_chan_close(void *ch) {
    cool_chan *c = cool_chan_use(ch);
    c->closed = 1;
    pthread_cond_broadcast(&c->not_full);
    pthread_cond_broadcast(&c->not_empty);
    pthread_mutex_unlock(&c->mu);
}

/* Gives up mu, which the caller holds, and when the channel is freed and no helper is
   left in it, releases the ring and parks the slot for the next channel. The caller
   touches the channel no more. */
static void cool_chan_leave(cool_chan *c) {
    int is_last = c->is_freed && c->bridges == 0;
    pthread_mutex_unlock(&c->mu);
    if (!is_last) {
        return;
    }
    free(c->buf);
    c->buf = NULL;
    cool_slot_give(&cool_chan_slots, c);
}

/* The awaitable channel receive bridge. A blocking bounded channel receive is
   made awaitable on the event loop without stalling the loop thread: a detached
   helper thread parks in cool_chan_bridge_recv off the loop thread and completes a
   loop future from off-thread when a value, the drained close, or the channel's
   free arrives. The live-thread gauge is raised before the helper is created and
   dropped strictly after the completion returns, then the loop is kicked, exactly
   the cool_thread_tramp discipline, so the deadlock gate never fires against a recv
   still in flight nor races the completion the helper performed.

   The dusk side foreign signature this backs (added in a later milestone):
     func cool_chan_recv_future(ch: *void, elem_size: int64) -> *void */
typedef struct {
    cool_chan *ch;
    void *fut;
    int64_t gen;
    int64_t elem_size;
} cool_recv_bridge;

/* The helper's receive: cool_chan_recv, but a free of the channel ends the wait
   too, and the helper leaves the channel's bridge count on the way out. Returns 0
   on success, 1 when the channel is closed and drained, and 2 when it was freed and
   is drained, zeroing the out buffer on both refusals. An element buffered at the
   free still goes to a helper counted then, one each, so whether the helper ran
   before the free or after it changes nothing; the count keeps the ring alive to
   read. The channel may be gone when this returns, so the caller touches it no
   more. */
static int64_t cool_chan_bridge_recv(cool_chan *c, void *out) {
    int64_t rc = 0;
    pthread_mutex_lock(&c->mu);
    while (c->len == 0 && !c->closed) {
        pthread_cond_wait(&c->not_empty, &c->mu);
    }
    if (c->len == 0) {
        rc = c->is_freed ? 2 : 1;
        memset(out, 0, (size_t)c->elem_size);
    } else {
        memcpy(out, c->buf + c->head * c->elem_size, (size_t)c->elem_size);
        c->head = (c->head + 1) % c->cap;
        c->len--;
        pthread_cond_signal(&c->not_full);
    }
    c->bridges--;
    cool_chan_leave(c);
    return rc;
}

/* Runs off the loop thread. Blocks in cool_chan_bridge_recv, then completes the
   loop future with the received bytes and an error: the closed-and-drained message
   cool_chan_recv's caller reads, the freed one, or none. The message is a C string
   the completion measures into the future's error. The completion is refusal
   tolerant, so a freed or already taken awaiter loses quietly with no fault, the
   racing completer rule, and so does a loop already stopped: the program cannot
   join this thread, so a free of the channel and then of the loop may both come
   before it runs. The gauge is dropped strictly after the completion returns and
   the loop kicked, so the completion is visible under the loop lock before the
   count can reach zero. */
static void *cool_chan_recv_bridge_main(void *arg) {
    cool_recv_bridge b = *(cool_recv_bridge *)arg;
    free(arg);
    void *buf = malloc((size_t)b.elem_size);
    if (!buf) {
        cool_thread_fatal(COOL_F_OOM, "out of memory");
    }
    int64_t rc = cool_chan_bridge_recv(b.ch, buf);
    const char *err = NULL;
    if (rc == 1) {
        err = "receive on a closed, drained channel";
    } else if (rc == 2) {
        err = "receive on a freed channel";
    }
    cool_future_complete_if_running(b.fut, b.gen, buf, err);
    free(buf);
    __atomic_fetch_sub(&cool_live_threads_n, 1, __ATOMIC_SEQ_CST);
    cool_loop_kick();
    return NULL;
}

/* Called on the loop thread from chan_recv_async. Mints the pending future,
   counts the helper into the channel, spawns it detached and blocked in
   cool_chan_bridge_recv, and returns the future handle for the caller to await.
   The count rises here and not in the helper, so a free that runs before the
   helper's first instruction still sees it. On a create failure the raised gauge
   and the count are dropped back and the future is completed with an error so the
   awaiter is never left parked on a recv that will never run; no awaiter can be
   parked yet at that point since the handle has not been returned, so the
   drop-then-complete order cannot false-fire the deadlock gate. */
void *cool_chan_recv_future(void *ch, int64_t elem_size) {
    void *fut = cool_future_new(elem_size);
    int64_t gen = cool_future_gen(fut);
    cool_recv_bridge *b = malloc(sizeof *b);
    if (!b) {
        cool_thread_fatal(COOL_F_OOM, "out of memory");
    }
    cool_chan *c = cool_chan_use(ch);
    b->ch = c;
    b->fut = fut;
    b->gen = gen;
    b->elem_size = elem_size;
    c->bridges++;
    pthread_mutex_unlock(&c->mu);
    // Raised before the create so the count can never dip below the number of
    // recvs in flight; a refused create takes it right back.
    __atomic_fetch_add(&cool_live_threads_n, 1, __ATOMIC_SEQ_CST);
    pthread_t t;
    if (cool_thread_create_masked(&t, NULL, cool_chan_recv_bridge_main, b) != 0) {
        __atomic_fetch_sub(&cool_live_threads_n, 1, __ATOMIC_SEQ_CST);
        void *zero = calloc(1, (size_t)elem_size);
        if (!zero) {
            cool_thread_fatal(COOL_F_OOM, "out of memory");
        }
        cool_future_complete_c(fut, gen, zero, "channel receive could not start a helper thread");
        free(zero);
        free(b);
        pthread_mutex_lock(&c->mu);
        c->bridges--;
        cool_chan_leave(c);
        return fut;
    }
    pthread_detach(t);
    return fut;
}

extern int64_t cool_net_resolve(void *host, int64_t port, void *recs, int64_t cap);
extern char *cool_net_resolve_error(void);
extern const char *cool_static_text(const char *msg);

/* The awaitable name resolution bridge owns a host copy until its detached
   helper completes a 32 byte address future. The live-thread gauge is raised
   before the helper is created and dropped strictly after the completion
   returns, then the loop is kicked, exactly the cool_chan_recv bridge discipline. */
typedef struct {
    char *host;
    int64_t port;
    void *fut;
    int64_t gen;
} cool_resolve_bridge;

/* Runs off the loop thread. Resolves one address and reads any resolver error
   immediately on this same thread, then completes the future with the record
   and the error's C string, which the completion measures on this thread. No
   address completes with a zero record and an error. The completion is refusal
   tolerant, so a freed or already taken awaiter loses quietly with no fault, the
   racing completer rule. The gauge is dropped strictly after the completion
   returns and the loop kicked, so the completion is visible under the loop lock
   before the count can reach zero. Frees the host copy and returns NULL after
   kicking the loop. */
static void *cool_net_resolve_bridge_main(void *arg) {
    cool_resolve_bridge bridge = *(cool_resolve_bridge *)arg;
    free(arg);
    uint8_t rec[32] = {0};
    int64_t count = cool_net_resolve(bridge.host, bridge.port, rec, 1);
    const char *err = NULL;
    if (count < 0) {
        // The resolver's text lives in the C library, so the future carries a
        // static copy of it, which a release or a free of the error passes over
        err = cool_static_text(cool_net_resolve_error());
    } else if (count == 0) {
        err = "no address found";
    }
    cool_future_complete_c(bridge.fut, bridge.gen, rec, err);
    free(bridge.host);
    __atomic_fetch_sub(&cool_live_threads_n, 1, __ATOMIC_SEQ_CST);
    cool_loop_kick();
    return NULL;
}

/* Mints a pending 32 byte future, copies host (NULL means empty), and spawns a
   detached resolver helper. Returns the future handle; allocation failure is
   fatal. On a create failure the raised gauge is dropped back and the future
   is completed with a zero record and an error so the awaiter is never left
   parked on a resolution that will never run; no awaiter can be parked yet at
   that point since the handle has not been returned, so the drop-then-complete
   order cannot false-fire the deadlock gate. */
void *cool_net_resolve_future(void *host, int64_t port) {
    void *fut = cool_future_new(32);
    int64_t gen = cool_future_gen(fut);
    cool_resolve_bridge *bridge = malloc(sizeof *bridge);
    if (!bridge) {
        cool_thread_fatal(COOL_F_OOM, "out of memory");
    }
    bridge->host = strdup(host ? (char *)host : "");
    if (!bridge->host) {
        cool_thread_fatal(COOL_F_OOM, "out of memory");
    }
    bridge->port = port;
    bridge->fut = fut;
    bridge->gen = gen;
    // Raised before the create so the count can never dip below the number of
    // resolutions in flight; a refused create takes it right back.
    __atomic_fetch_add(&cool_live_threads_n, 1, __ATOMIC_SEQ_CST);
    pthread_t thread;
    if (cool_thread_create_masked(&thread, NULL, cool_net_resolve_bridge_main, bridge) != 0) {
        __atomic_fetch_sub(&cool_live_threads_n, 1, __ATOMIC_SEQ_CST);
        void *zero = calloc(1, 32);
        if (!zero) {
            cool_thread_fatal(COOL_F_OOM, "out of memory");
        }
        cool_future_complete_c(fut, gen, zero, "name resolution could not start a helper thread");
        free(zero);
        free(bridge->host);
        free(bridge);
        return fut;
    }
    pthread_detach(thread);
    return fut;
}

/* Mutexes and condition variables, thin wrappers over pthread with the named
   fault contract the rest of the runtime keeps. The mutex is the error
   checking kind, so relocking by the holder and unlocking by a non holder,
   both undefined in the default pthread flavor, abort with a message instead.
   Condvars run on CLOCK_MONOTONIC like the channel's, ready for timed waits.

   Each is a slot of a pool, see handle_slots.h, and the handle dusk holds carries the
   slot's generation, so an operation through a handle whose mutex or condvar was freed
   faults by name even when a new one holds the slot. The pthread object is made with
   the slot and lasts as long as it does, so an operation that races a free always has a
   live lock to take and a live condvar to signal, and the generation decides.

   A --sanitize=thread build makes the pthread mutex again for each tenant instead.
   Thread sanitizer keeps the order locks are taken in by address, and would read two
   mutexes that held one slot in turn as one lock taken in both orders. There a freed
   slot rests, its lock still live, until COOL_MUTEX_REST more are freed, and only then
   is the lock destroyed and the slot parked, so an operation that races the free meets
   a live lock and the runtime's fault there too. */
static cool_slots cool_mutex_slots = COOL_SLOTS_INIT(pthread_mutex_t, COOL_KIND_MUTEX);

#ifdef COOL_TSAN
#define COOL_MUTEX_REST 16384
#define COOL_MUTEX_PER_TENANT 1
static pthread_mutex_t cool_mutex_rest_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t *cool_mutex_rest[COOL_MUTEX_REST];
static int64_t cool_mutex_rest_at = 0;

/* Rests a freed mutex, and parks the slot that has rested longest in its place. */
static void cool_mutex_park(pthread_mutex_t *mu) {
    pthread_mutex_lock(&cool_mutex_rest_mu);
    pthread_mutex_t *rested = cool_mutex_rest[cool_mutex_rest_at];
    cool_mutex_rest[cool_mutex_rest_at] = mu;
    cool_mutex_rest_at = (cool_mutex_rest_at + 1) % COOL_MUTEX_REST;
    pthread_mutex_unlock(&cool_mutex_rest_mu);
    if (rested) {
        // Taken once more, so the destroy comes after a stale lock's own unlock
        if (pthread_mutex_trylock(rested) == 0) {
            pthread_mutex_unlock(rested);
        }
        pthread_mutex_destroy(rested);
        cool_slot_give(&cool_mutex_slots, rested);
    }
}
#else
#define COOL_MUTEX_PER_TENANT 0

static void cool_mutex_park(pthread_mutex_t *mu) {
    cool_slot_give(&cool_mutex_slots, mu);
}
#endif

/* The mutex h names, or the fault stale names for a handle that is null or whose
   mutex was freed. */
static pthread_mutex_t *cool_mutex_of(void *h, const char *stale) {
    if (!h) {
        cool_thread_fatal(COOL_F_THREAD, stale);
    }
    if (!cool_tag_is_current(h, COOL_KIND_MUTEX)) {
        cool_handle_refuse(h, COOL_KIND_MUTEX, stale);
    }
    return (pthread_mutex_t *)cool_tag_ptr(h);
}

void *cool_mutex_new(void) {
    int isFresh = 0;
    pthread_mutex_t *m = (pthread_mutex_t *)cool_slot_take(&cool_mutex_slots, &isFresh);
    if (!m) {
        cool_thread_fatal(COOL_F_OOM, "out of memory");
    }
    if (!isFresh && !COOL_MUTEX_PER_TENANT) {
        return cool_slot_handle(m);
    }
    pthread_mutexattr_t ma;
    if (pthread_mutexattr_init(&ma) != 0
        || pthread_mutexattr_settype(&ma, PTHREAD_MUTEX_ERRORCHECK) != 0
        || pthread_mutex_init(m, &ma) != 0) {
        cool_thread_fatal(COOL_F_THREAD, "mutex init failed");
    }
    pthread_mutexattr_destroy(&ma);
    return cool_slot_handle(m);
}

/* Each fault names the actual misuse. The error checking kind reports the
   canonical codes for a relock and a foreign unlock; a generation that moved on,
   or any other code, means the handle itself is dead, which is the double free
   and use after free family, named as such. The generation is
   compared before the lock, so a stale handle never waits on the slot's next
   tenant, and again once it is held: a free takes the lock to move the
   generation on, so the second answer cannot change under the holder. A free that
   comes between the first compare and the lock leaves the pthread mutex live, as said
   above, so there is a lock to take and the second compare faults. An unlock needs no
   second compare, since a mutex its caller holds is not freed, and one its caller does
   not hold is not unlocked. */
void cool_mutex_lock(void *h) {
    static const char stale[] = "lock of an invalid or freed mutex";
    pthread_mutex_t *m = cool_mutex_of(h, stale);
    int rc = pthread_mutex_lock(m);
    if (rc == EDEADLK) {
        cool_thread_fatal(COOL_F_THREAD, "mutex relocked by the thread that holds it");
    }
    if (rc != 0) {
        cool_thread_fatal(COOL_F_THREAD, stale);
    }
    if (!cool_tag_is_current(h, COOL_KIND_MUTEX)) {
        pthread_mutex_unlock(m);
        cool_thread_fatal(COOL_F_THREAD, stale);
    }
}

void cool_mutex_unlock(void *h) {
    int rc = pthread_mutex_unlock(cool_mutex_of(h, "unlock of an invalid or freed mutex"));
    if (rc == EPERM) {
        cool_thread_fatal(COOL_F_THREAD, "mutex unlocked by a thread that does not hold it");
    }
    if (rc != 0) {
        cool_thread_fatal(COOL_F_THREAD, "unlock of an invalid or freed mutex");
    }
}

/* Frees the mutex. A trylock probe catches a live holder, including this
   thread, and aborts rather than destroying a lock someone sits inside. A
   stale handle, or a probe code outside busy and deadlock, is the double free,
   named as such. The generation moves on while the probe holds the lock, so of
   two frees that race one ends the mutex and the other faults. */
void cool_mutex_free(void *h) {
    static const char stale[] = "free of an invalid or freed mutex";
    pthread_mutex_t *mu = cool_mutex_of(h, stale);
    int rc = pthread_mutex_trylock(mu);
    if (rc == EBUSY || rc == EDEADLK) {
        cool_thread_fatal(COOL_F_THREAD, "mutex freed while held");
    }
    if (rc != 0) {
        cool_thread_fatal(COOL_F_THREAD, stale);
    }
    int isEnded = cool_slot_end(&cool_mutex_slots, h);
    pthread_mutex_unlock(mu);
    if (!isEnded) {
        cool_thread_fatal(COOL_F_THREAD, stale);
    }
    cool_mutex_park(mu);
}

/* The condvar record carries a waiter count beside the pthread object, so
   freeing a condvar someone waits on faults by name, the channel's contract,
   instead of leaving that thread asleep for good. */
typedef struct {
    pthread_cond_t cv;
    int64_t waiters;
} cool_cond;

static cool_slots cool_cond_slots = COOL_SLOTS_INIT(cool_cond, COOL_KIND_CONDVAR);

/* The condvar h names, or the fault stale names for a handle whose condvar was
   freed. */
static cool_cond *cool_cond_of(void *h, const char *stale) {
    if (!h) {
        cool_thread_fatal(COOL_F_THREAD, "use of a condvar that was never made; make one with cond_new");
    }
    if (!cool_tag_is_current(h, COOL_KIND_CONDVAR)) {
        cool_handle_refuse(h, COOL_KIND_CONDVAR, stale);
    }
    return (cool_cond *)cool_tag_ptr(h);
}

void *cool_cond_new(void) {
    int isFresh = 0;
    cool_cond *c = (cool_cond *)cool_slot_take(&cool_cond_slots, &isFresh);
    if (!c) {
        cool_thread_fatal(COOL_F_OOM, "out of memory");
    }
    if (!isFresh) {
        return cool_slot_handle(c);
    }
    __atomic_store_n(&c->waiters, 0, __ATOMIC_SEQ_CST);
    pthread_condattr_t ca;
    if (pthread_condattr_init(&ca) != 0
        || pthread_condattr_setclock(&ca, CLOCK_MONOTONIC) != 0
        || pthread_cond_init(&c->cv, &ca) != 0) {
        cool_thread_fatal(COOL_F_THREAD, "condvar init failed");
    }
    pthread_condattr_destroy(&ca);
    return cool_slot_handle(c);
}

/* Waits on the condvar, releasing and reacquiring the mutex around the sleep.
   The caller must hold the mutex; a violation aborts by name. The waiter
   count rises before the mutex is released inside the wait, so a thread that
   acquires the mutex afterward observes the waiter. Wakeups can be spurious,
   so callers loop on their predicate.

   The condvar's generation is compared again once the waiter is counted. A free
   moves the generation on and then reads the count, so of a wait and a free that
   race at least one sees the other and faults. The mutex is given up for the
   sleep, so its handle is compared again after it: one freed meanwhile is a fault
   and not a return holding the slot's next tenant. */
void cool_cond_wait(void *cv, void *m) {
    static const char staleCond[] = "use of a freed condvar";
    static const char staleMutex[] = "condvar wait on an invalid or freed mutex";
    cool_cond *c = cool_cond_of(cv, staleCond);
    pthread_mutex_t *mu = cool_mutex_of(m, staleMutex);
    __atomic_fetch_add(&c->waiters, 1, __ATOMIC_SEQ_CST);
    if (!cool_tag_is_current(cv, COOL_KIND_CONDVAR)) {
        __atomic_fetch_sub(&c->waiters, 1, __ATOMIC_SEQ_CST);
        cool_thread_fatal(COOL_F_THREAD, staleCond);
    }
    int rc = pthread_cond_wait(&c->cv, mu);
    __atomic_fetch_sub(&c->waiters, 1, __ATOMIC_SEQ_CST);
    if (rc == EPERM) {
        cool_thread_fatal(COOL_F_THREAD, "condvar wait without holding the mutex");
    }
    if (rc != 0) {
        cool_thread_fatal(COOL_F_THREAD, staleMutex);
    }
    if (!cool_tag_is_current(m, COOL_KIND_MUTEX)) {
        pthread_mutex_unlock(mu);
        cool_thread_fatal(COOL_F_THREAD, staleMutex);
    }
}

/* Wakes one waiter, or all of them. The generation is compared once, before the pthread
   call, and a free on another thread may come between the two. Nothing is pinned for
   that, since the pthread condvar is made with the slot and never destroyed: the call
   always meets a live condvar, and the free, which moves the generation on and leaves
   the condvar as it is, never waits on it. A wake that lands after the free finds no
   waiter, for a condvar with one is not freed, or, once the slot has a new tenant, wakes
   a waiter of that one early, which the loop every wait sits in already allows for, and
   takes no other wake away. So it is as if the wake had come just before the free. */
void cool_cond_signal(void *cv) {
    pthread_cond_signal(&cool_cond_of(cv, "use of a freed condvar")->cv);
}

void cool_cond_broadcast(void *cv) {
    pthread_cond_broadcast(&cool_cond_of(cv, "use of a freed condvar")->cv);
}

/* Frees the condvar. Freeing while a thread waits on it is fatal, caught
   through the waiter count, since no signal could reach that thread again.
   The count is read before the generation moves on, so the fault leaves the
   condvar whole for the hook, and once more after it, for a wait that raced
   the first read. A count of 0 says every waiter has left pthread_cond_wait,
   so the slot's condvar is ready for its next tenant as it stands. */
void cool_cond_free(void *cv) {
    static const char stale[] = "condvar freed twice";
    static const char waited[] = "condvar freed while threads wait on it";
    cool_cond *c = cool_cond_of(cv, stale);
    if (__atomic_load_n(&c->waiters, __ATOMIC_SEQ_CST) != 0) {
        cool_thread_fatal(COOL_F_THREAD, waited);
    }
    if (!cool_slot_end(&cool_cond_slots, cv)) {
        cool_thread_fatal(COOL_F_THREAD, stale);
    }
    if (__atomic_load_n(&c->waiters, __ATOMIC_SEQ_CST) != 0) {
        cool_thread_fatal(COOL_F_THREAD, waited);
    }
    cool_slot_give(&cool_cond_slots, c);
}

/* Frees the channel. Freeing while a thread is blocked inside a send or recv
   is fatal, caught best effort under the monitor lock. The sanctioned order
   is close, then join every thread that touches the channel, then free. An
   awaitable receive still outstanding is no such thread: its helper is woken, its
   future completes with an element still buffered or, when none is left, with an
   error, and the storage lives until the helper has left. The generation moves on
   here all the same, so from this free on every handle to the channel is stale and a
   second free is fatal, whether a helper still holds the storage or a new channel
   does. */
void cool_chan_free(void *ch) {
    cool_chan *c = cool_chan_enter(ch, "channel freed twice");
    if (c->waiters > 0) {
        pthread_mutex_unlock(&c->mu);
        cool_thread_fatal(COOL_F_THREAD, "channel freed while threads wait on it");
    }
    cool_slot_end(&cool_chan_slots, ch);
    c->is_freed = 1;
    c->closed = 1;
    pthread_cond_broadcast(&c->not_empty);
    cool_chan_leave(c);
}

/* The global thread pool, a process singleton with a fixed worker count and
   an unbounded FIFO queue, so a submission never blocks the submitter. The
   0.4.0 event loop depends on that never blocking contract for its offload
   path. The pool starts once per process; after a shutdown it stays down. */
typedef struct cool_pool_task {
    void (*fn)(void *);
    void *env;
    struct cool_pool_task *next;
} cool_pool_task;

typedef struct {
    pthread_mutex_t mu;
    pthread_cond_t ready;
    cool_pool_task *head;
    cool_pool_task *tail;
    pthread_t *workers;
    int64_t nworkers;
    int running;
    int shutting;
    int done;
} cool_pool;

static cool_pool cool_the_pool = {
    PTHREAD_MUTEX_INITIALIZER, PTHREAD_COND_INITIALIZER,
    NULL, NULL, NULL, 0, 0, 0, 0,
};

/* Set on every pool worker, so a task that calls pool_shutdown is caught by
   name instead of joining its own thread, which POSIX leaves undefined. */
static __thread int cool_on_pool_worker = 0;

/* Whether the calling thread is a pool worker, which the fault hook's waiter may
   not be: a worker parked for good would stall every later task. */
int64_t cool_thread_on_pool_worker(void) {
    return cool_on_pool_worker;
}

/* Workers pull tasks in submission order and exit once a shutdown is flagged
   and the queue has drained, so every accepted task runs exactly once. The
   environment block is freed after the body returns, the spawn contract. */
static void *cool_pool_worker(void *arg) {
    (void)arg;
    cool_pool *p = &cool_the_pool;
    cool_on_pool_worker = 1;
    for (;;) {
        pthread_mutex_lock(&p->mu);
        while (!p->head && !p->shutting) {
            pthread_cond_wait(&p->ready, &p->mu);
        }
        cool_pool_task *t = p->head;
        if (!t) {
            pthread_mutex_unlock(&p->mu);
            return NULL;
        }
        p->head = t->next;
        if (!p->head) {
            p->tail = NULL;
        }
        pthread_mutex_unlock(&p->mu);
        t->fn(t->env);
        free(t->env);
        free(t);
        __atomic_fetch_sub(&cool_pool_inflight_n, 1, __ATOMIC_SEQ_CST);
        cool_loop_kick();
    }
}

/* Starts the singleton with a fixed worker count. Returns 0 on success and 1
   when the count is below one, the pool is already running, the pool was
   already shut down, or a worker thread cannot start, in which case any
   workers that did start are shut down again before returning. */
int64_t cool_pool_start(int64_t workers) {
    cool_pool *p = &cool_the_pool;
    if (workers < 1) {
        return 1;
    }
    pthread_mutex_lock(&p->mu);
    if (p->running || p->shutting) {
        pthread_mutex_unlock(&p->mu);
        return 1;
    }
    p->workers = malloc((size_t)workers * sizeof(pthread_t));
    if (!p->workers) {
        pthread_mutex_unlock(&p->mu);
        return 1;
    }
    p->nworkers = 0;
    p->running = 1;
    for (int64_t i = 0; i < workers; i++) {
        if (cool_thread_create_masked(&p->workers[i], NULL, cool_pool_worker, NULL) != 0) {
            // Unwind to pristine: stop the workers that did start, then clear
            // the shutting flag, so a transient thread limit does not poison
            // the pool for the rest of the process and a retry can start it.
            p->running = 0;
            p->shutting = 1;
            pthread_cond_broadcast(&p->ready);
            int64_t started = p->nworkers;
            pthread_t *ws = p->workers;
            p->workers = NULL;
            pthread_mutex_unlock(&p->mu);
            for (int64_t j = 0; j < started; j++) {
                pthread_join(ws[j], NULL);
            }
            free(ws);
            pthread_mutex_lock(&p->mu);
            p->shutting = 0;
            p->nworkers = 0;
            pthread_cond_broadcast(&p->ready);
            pthread_mutex_unlock(&p->mu);
            return 1;
        }
        p->nworkers++;
    }
    pthread_mutex_unlock(&p->mu);
    return 0;
}

/* Queues fn(env) on the pool without blocking. Returns 0 when accepted and 1
   when the pool is not running, before a start or after a shutdown, in which
   case glue(env) runs and env is freed here because no worker will ever run the
   body; glue is the environment's release, or null for an environment that owns
   nothing, and it runs after the pool's lock is given up. Queue node exhaustion
   aborts like every allocation the runtime owns. A task the pool accepted always
   runs: shutdown drains the queue before it joins the workers. */
int64_t cool_pool_submit_g(void *fn, void *env, void *glue) {
    cool_fnval_entry_check(fn);
    cool_pool *p = &cool_the_pool;
    pthread_mutex_lock(&p->mu);
    if (!p->running) {
        pthread_mutex_unlock(&p->mu);
        cool_env_glue_run(glue, env);
        free(env);
        return 1;
    }
    cool_pool_task *t = malloc(sizeof(cool_pool_task));
    if (!t) {
        pthread_mutex_unlock(&p->mu);
        cool_thread_fatal(COOL_F_OOM, "out of memory");
    }
    t->fn = cool_body_fn(fn);
    t->env = env;
    t->next = NULL;
    if (p->tail) {
        p->tail->next = t;
    } else {
        p->head = t;
    }
    p->tail = t;
    __atomic_fetch_add(&cool_pool_inflight_n, 1, __ATOMIC_SEQ_CST);
    pthread_cond_signal(&p->ready);
    pthread_mutex_unlock(&p->mu);
    return 0;
}

/* The submit with no environment glue, kept for IR that calls it by this name. */
int64_t cool_pool_submit(void *fn, void *env) {
    return cool_pool_submit_g(fn, env, NULL);
}

/* Stops accepting submissions, lets the workers drain everything already
   queued, and joins them. Idempotent, and a no op before the pool starts.
   A task still running when shutdown is called finishes normally, and a
   submit it makes after the flag flips is refused like any other. When two
   threads race here, the loser waits until the winner's drain and join
   complete, so every caller returns with the guarantee, not just the winner.
   Calling this from inside a pool task is fatal by name: the worker would
   join itself, which POSIX leaves undefined, or wait on its own completion. */
void cool_pool_shutdown(void) {
    cool_pool *p = &cool_the_pool;
    if (cool_on_pool_worker) {
        cool_thread_fatal(COOL_F_THREAD, "the thread pool cannot shut down from inside a pool task");
    }
    pthread_mutex_lock(&p->mu);
    if (!p->running) {
        while (p->shutting && !p->done) {
            pthread_cond_wait(&p->ready, &p->mu);
        }
        pthread_mutex_unlock(&p->mu);
        return;
    }
    p->running = 0;
    p->shutting = 1;
    pthread_cond_broadcast(&p->ready);
    int64_t n = p->nworkers;
    pthread_t *ws = p->workers;
    p->workers = NULL;
    pthread_mutex_unlock(&p->mu);
    for (int64_t i = 0; i < n; i++) {
        pthread_join(ws[i], NULL);
    }
    free(ws);
    pthread_mutex_lock(&p->mu);
    p->done = 1;
    pthread_cond_broadcast(&p->ready);
    pthread_mutex_unlock(&p->mu);
}

/* The number of processors currently online, at least one. */
int64_t cool_ncpu(void) {
    long n = sysconf(_SC_NPROCESSORS_ONLN);
    if (n < 1) {
        return 1;
    }
    return (int64_t)n;
}
