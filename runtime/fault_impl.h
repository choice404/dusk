/* fault_impl.h: the fault funnel, the one path every fault takes to end the
   process, and the fault hook a program may claim. Compiled once, by fault.c, so
   its functions are defined exactly once in a link. Its wasm branches are for a wasm
   runtime that links it; the playground links runtime.c and wasm_shim.c alone, and
   neither reaches a fault entry yet. Not a standalone header: the including file
   defines _GNU_SOURCE first on a native target.

   The funnel, cool_fault and the std entry cool_std_fault:

     1. Note the entry time on CLOCK_MONOTONIC, which every later wait is measured
        from, and unlock every mutex on this thread's held lock list, newest first.
     2. Move the state from idle or claimed to faulting. A thread that loses this race
        writes its own line from a stack buffer and parks for good, unless it is the
        hook's thread, which adds " (inside the fault hook)" and ends the process at
        once with the first fault's status.
     3. The winner writes the class, the status, the location, and the text into the
        static record, which the hook later reads in place.
     4. Flush stdout if its lock is free, never waiting on it, and write the line,
        "fatal: <text>[ at <loc>]", with write(2).
     5. Run the runtime's fault actions in the order they were added.
     6. A library build aborts here; the wasm build traps.
     7. With no hook claimed, end the process.
     8. With one claimed: release the reserve for an out of memory fault, release the
        waiter, and wait for it to arrive, at most the smaller of the limit and one
        second from entry, then for its thread to finish, until entry plus the limit.
        Either wait running out writes its own line.
     9. Flush stdout again if its lock is free, for the hook's own prints, then
        _exit with the class status, or abort under DUSK_FAULT=abort. A trap follows
        either call, so a program that defines its own _exit or abort through
        export "C" still cannot make a fault return.

   During a fault every other way out parks the thread that takes it: exit, a return
   from main included, through the atexit guard, and cool_proc_exit from any thread
   but the hook's. So the process ends with the class status, or with the status the
   hook's thread hands cool_proc_exit, and never with another. */

#ifndef COOL_FAULT_IMPL_H
#define COOL_FAULT_IMPL_H

#include <errno.h>
#include <inttypes.h>
#include <pthread.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "cool_fault.h"

#if !defined(__wasm__)
#include <sys/mman.h>
#define COOL_FAULT_NATIVE 1
#endif

/* The hook exists natively outside a library build. A library's host owns the
   process, so a fault there writes its line and aborts, and nothing can be claimed;
   the wasm build has one thread and traps. */
#if defined(COOL_FAULT_NATIVE) && !defined(COOL_LIB_BUILD)
#define COOL_FAULT_HOOK 1
#endif

/* The fault state, one word every thread reads and moves with atomics. */
#define COOL_FS_IDLE 0     /* no fault and no hook claimed */
#define COOL_FS_CLAIMED 1  /* a hook is claimed and no fault has come */
#define COOL_FS_FAULTING 2 /* the first fault writes its line and runs the actions */
#define COOL_FS_HOOK 3     /* the waiter is released to run the hook */
#define COOL_FS_DONE 4     /* the hook's thread is finished */
#define COOL_FS_ENDING 5   /* the funnel stopped waiting and ends the process */

#define COOL_F_LOC_CAP 512
#define COOL_F_TEXT_CAP 1024
#define COOL_F_LINE_CAP 1600
#define COOL_F_LOST_TEXT 384
#define COOL_F_LOST_LINE 512
#define COOL_F_HELD_CAP 4
#define COOL_F_ACTIONS 8
#define COOL_F_ARRIVAL_MS 1000
#define COOL_F_LIMIT_MAX 600000
#define COOL_F_RESERVE (256 * 1024)

/* The first fault's record, written once by the thread that wins the state and read
   in place afterwards, by the hook through std.fault among others, so a view of the
   location or the text stays good until the process ends. Both texts end in a NUL. */
typedef struct {
    int cls;
    int status;
    int64_t loc_len;
    int64_t text_len;
    char loc[COOL_F_LOC_CAP];
    char text[COOL_F_TEXT_CAP];
    char line[COOL_F_LINE_CAP];
} cool_fault_record;

static cool_fault_record cool_fault_rec;
static int cool_fault_state = COOL_FS_IDLE;
static int cool_fault_rec_ready = 0;
static int cool_fault_first_status = 0;
#ifdef COOL_FAULT_HOOK
static int cool_fault_abort_mode = 0;
#endif

/* Reached through volatile pointers, so the compiler cannot read the C library's
   noreturn on exit, _exit, and abort and drop the trap written after each call. */
static void (*volatile cool_fault_clean_exit_fn)(int) = exit;
#ifdef COOL_FAULT_NATIVE
static void (*volatile cool_fault_exit_fn)(int) = _exit;
static void (*volatile cool_fault_abort_fn)(void) = abort;
#endif

/* The held lock list. */
static _Thread_local pthread_mutex_t *cool_fault_held[COOL_F_HELD_CAP];
static _Thread_local int cool_fault_held_n = 0;

/* The fault actions, each with the sequence number its add took, which orders the
   run and makes a stale id remove nothing. */
typedef struct {
    void (*fn)(void *);
    void *arg;
    int seq;
} cool_fault_action;

static cool_fault_action cool_fault_actions[COOL_F_ACTIONS];
static int cool_fault_action_seq = 0;
static pthread_mutex_t cool_fault_act_mu = PTHREAD_MUTEX_INITIALIZER;

#ifdef COOL_FAULT_HOOK
/* The handshake between the funnel and the waiter. The mutex guards arrived and the
   moves of the state past faulting; the condvar runs on CLOCK_MONOTONIC. */
static pthread_mutex_t cool_fault_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cool_fault_cv;
static pthread_once_t cool_fault_once = PTHREAD_ONCE_INIT;
static pthread_key_t cool_fault_key;
static int cool_fault_ready = 0;
static int cool_fault_arrived = 0;
static int cool_fault_waiter_known = 0;
static pthread_t cool_fault_waiter;
static int64_t cool_fault_limit_ms = 0;
static int64_t cool_fault_token = 0;
static void *cool_fault_reserve = NULL;

extern void *cool_gen_alloc(int64_t n);
extern void cool_gen_free(void *p);
#endif

/* The innermost call site of the program's own files under --heap-sites, for a
   fault that names no location of its own. TODO: read the top of heap_sites.h's site
   stack once runtime.c exports it; until then such a fault names none. */
static const char *cool_fault_site(void) {
    return NULL;
}

/* Lowers (delta -1) or raises (delta +1) the live thread gauge around the wait, so
   a waiter parked in fault_wait does not keep the event loop's deadlock check from
   firing, and kicks the loop to look again. TODO: call thread.c's gauge once it
   exports one; until then a waiter counts as a live thread. */
#ifdef COOL_FAULT_HOOK
static void cool_fault_gauge(int64_t delta) {
    (void)delta;
}

/* Whether the calling thread runs pool tasks, which fault_wait refuses, since a
   worker parked for good would stall every later task and the pool's shutdown.
   TODO: ask thread.c once it exports the answer; until then every thread may wait. */
static int cool_fault_on_pool_worker(void) {
    return 0;
}
#endif

/* Parks the calling thread for good. The process ends around it. */
__attribute__((noreturn)) static void cool_fault_park(void) {
#ifdef COOL_FAULT_NATIVE
    for (;;) {
        pause();
    }
#else
    __builtin_trap();
#endif
}

/* Flushes stdout when no other thread holds its lock: a thread blocked writing a
   full pipe holds it, and the funnel must never wait on that. The lock is
   recursive, so a flush under it is legal. */
static void cool_fault_flush_try(void) {
#ifdef COOL_FAULT_NATIVE
    if (ftrylockfile(stdout) == 0) {
        fflush(stdout);
        funlockfile(stdout);
    }
#else
    fflush(stdout);
#endif
}

/* Writes n bytes to stderr with write(2), across short writes and interruptions. */
static void cool_fault_write(const char *p, size_t n) {
    while (n > 0) {
        ssize_t w = write(2, p, n);
        if (w < 0 && errno == EINTR) {
            continue;
        }
        if (w <= 0) {
            return;
        }
        p += w;
        n -= (size_t)w;
    }
}

/* Appends up to n bytes of src to line, never past limit. */
static void cool_fault_put(char *line, size_t limit, size_t *used, const char *src, size_t n) {
    if (*used >= limit) {
        return;
    }
    size_t room = limit - *used;
    if (n > room) {
        n = room;
    }
    memcpy(line + *used, src, n);
    *used += n;
}

/* Writes "fatal: <text>[ at <loc>][<suffix>]\n" into line, cutting the text and the
   location to fit cap while the suffix and the newline always fit, and answers the
   length. */
static size_t cool_fault_compose(char *line, size_t cap, const char *text, size_t text_len, const char *loc,
                                 const char *suffix) {
    size_t tail = suffix ? strlen(suffix) : 0;
    size_t used = 0;
    cool_fault_put(line, cap - 1 - tail, &used, "fatal: ", 7);
    cool_fault_put(line, cap - 1 - tail, &used, text, text_len);
    if (loc && loc[0]) {
        cool_fault_put(line, cap - 1 - tail, &used, " at ", 4);
        cool_fault_put(line, cap - 1 - tail, &used, loc, strlen(loc));
    }
    if (suffix) {
        cool_fault_put(line, cap - 1, &used, suffix, tail);
    }
    line[used] = '\n';
    return used + 1;
}

/* The fault's text into dst, terminated: formatted from fmt and ap when fmt is set,
   else the n bytes at bytes, cut to fit cap. Answers its length. */
static size_t cool_fault_text(char *dst, size_t cap, const char *bytes, int64_t n, const char *fmt, va_list *ap) {
    size_t len = 0;
    if (fmt) {
        int w = vsnprintf(dst, cap, fmt, *ap);
        len = w < 0 ? 0 : (size_t)w;
        if (len >= cap) {
            len = cap - 1;
        }
    } else if (bytes && n > 0) {
        len = (uint64_t)n < (uint64_t)(cap - 1) ? (size_t)n : cap - 1;
        memcpy(dst, bytes, len);
    }
    dst[len] = 0;
    return len;
}

/* Unlocks every mutex on this thread's held list, newest first. */
static void cool_fault_unhold(void) {
    int n = cool_fault_held_n < COOL_F_HELD_CAP ? cool_fault_held_n : COOL_F_HELD_CAP;
    for (int i = n - 1; i >= 0; i--) {
        pthread_mutex_unlock(cool_fault_held[i]);
    }
    cool_fault_held_n = 0;
}

void cool_fault_hold(pthread_mutex_t *m) {
    if (cool_fault_held_n < COOL_F_HELD_CAP) {
        cool_fault_held[cool_fault_held_n] = m;
    }
    cool_fault_held_n++;
}

void cool_fault_release(pthread_mutex_t *m) {
    int n = cool_fault_held_n;
    if (n <= 0) {
        return;
    }
    if (n > COOL_F_HELD_CAP) {
        cool_fault_held_n = n - 1;
        return;
    }
    for (int i = n - 1; i >= 0; i--) {
        if (cool_fault_held[i] != m) {
            continue;
        }
        for (int j = i; j < n - 1; j++) {
            cool_fault_held[j] = cool_fault_held[j + 1];
        }
        cool_fault_held_n = n - 1;
        return;
    }
}

int cool_fault_action_add(void (*fn)(void *), void *arg) {
    if (!fn) {
        return -1;
    }
    pthread_mutex_lock(&cool_fault_act_mu);
    for (int i = 0; i < COOL_F_ACTIONS; i++) {
        if (cool_fault_actions[i].fn) {
            continue;
        }
        cool_fault_action_seq = cool_fault_action_seq >= (1 << 26) ? 1 : cool_fault_action_seq + 1;
        cool_fault_actions[i].fn = fn;
        cool_fault_actions[i].arg = arg;
        cool_fault_actions[i].seq = cool_fault_action_seq;
        pthread_mutex_unlock(&cool_fault_act_mu);
        return cool_fault_action_seq * COOL_F_ACTIONS + i;
    }
    pthread_mutex_unlock(&cool_fault_act_mu);
    return -1;
}

void cool_fault_action_remove(int id) {
    if (id < COOL_F_ACTIONS) {
        return;
    }
    int slot = id % COOL_F_ACTIONS;
    int seq = id / COOL_F_ACTIONS;
    pthread_mutex_lock(&cool_fault_act_mu);
    if (cool_fault_actions[slot].fn && cool_fault_actions[slot].seq == seq) {
        cool_fault_actions[slot].fn = NULL;
        cool_fault_actions[slot].arg = NULL;
        cool_fault_actions[slot].seq = 0;
    }
    pthread_mutex_unlock(&cool_fault_act_mu);
}

/* Runs the fault actions in the order they were added, from a copy taken under the
   lock, so an action never runs with it held. */
static void cool_fault_run_actions(void) {
    cool_fault_action run[COOL_F_ACTIONS];
    int n = 0;
    pthread_mutex_lock(&cool_fault_act_mu);
    for (int i = 0; i < COOL_F_ACTIONS; i++) {
        if (!cool_fault_actions[i].fn) {
            continue;
        }
        int j = n++;
        while (j > 0 && run[j - 1].seq > cool_fault_actions[i].seq) {
            run[j] = run[j - 1];
            j--;
        }
        run[j] = cool_fault_actions[i];
    }
    pthread_mutex_unlock(&cool_fault_act_mu);
    for (int i = 0; i < n; i++) {
        run[i].fn(run[i].arg);
    }
}

/* Whether the calling thread is the fault hook's, the waiter fault_wait recorded. */
static int cool_fault_on_hook_thread(void) {
#ifdef COOL_FAULT_HOOK
    return __atomic_load_n(&cool_fault_waiter_known, __ATOMIC_ACQUIRE)
        && pthread_equal(pthread_self(), cool_fault_waiter);
#else
    return 0;
#endif
}

/* Ends the process with status: _exit, or abort under DUSK_FAULT=abort and in a
   library build, then a trap; the wasm build traps. */
__attribute__((noreturn)) static void cool_fault_end(int status) {
#if !defined(COOL_FAULT_NATIVE)
    (void)status;
    __builtin_trap();
#elif defined(COOL_LIB_BUILD)
    (void)status;
    cool_fault_abort_fn();
    __builtin_trap();
#else
    cool_fault_flush_try();
    if (cool_fault_abort_mode) {
        cool_fault_abort_fn();
        __builtin_trap();
    }
    cool_fault_exit_fn(status);
    __builtin_trap();
#endif
}

/* A fault on a thread that lost the state to an earlier one: its own line, then the
   park, or on the hook's thread the end with the first fault's status. */
__attribute__((noreturn)) static void cool_fault_lost(const char *loc, const char *bytes, int64_t n, const char *fmt,
                                                      va_list *ap) {
    char text[COOL_F_LOST_TEXT];
    char line[COOL_F_LOST_LINE];
    size_t text_len = cool_fault_text(text, sizeof text, bytes, n, fmt, ap);
    int isHook = cool_fault_on_hook_thread();
    size_t len = cool_fault_compose(line, sizeof line, text, text_len, loc, isHook ? " (inside the fault hook)" : NULL);
    cool_fault_write(line, len);
    if (isHook) {
        cool_fault_end(__atomic_load_n(&cool_fault_first_status, __ATOMIC_SEQ_CST));
    }
    cool_fault_park();
}

#ifdef COOL_FAULT_HOOK
/* t plus ms milliseconds. */
static struct timespec cool_fault_after(struct timespec t, int64_t ms) {
    t.tv_sec += (time_t)(ms / 1000);
    t.tv_nsec += (long)((ms % 1000) * 1000000);
    if (t.tv_nsec >= 1000000000L) {
        t.tv_sec += 1;
        t.tv_nsec -= 1000000000L;
    }
    return t;
}

/* Gives the reserve's address space back, once, so the hook of an out of memory
   fault has room to allocate. */
static void cool_fault_reserve_release(void) {
    void *p = __atomic_exchange_n(&cool_fault_reserve, NULL, __ATOMIC_SEQ_CST);
    if (p) {
        munmap(p, COOL_F_RESERVE);
    }
}

/* The waiter's half of the handshake, for a timed out funnel: a line of its own. */
static void cool_fault_waited_out(const char *what, int64_t ms) {
    char line[160];
    int w = snprintf(line, sizeof line, "fatal: %s %" PRId64 " ms\n", what, ms);
    if (w > 0) {
        cool_fault_write(line, (size_t)w < sizeof line ? (size_t)w : sizeof line - 1);
    }
}

/* Step 8: releases the waiter and waits for it to arrive and then to finish, each
   wait measured from the fault's entry. Returns once the hook is done or a wait ran
   out, the state then done or ending. */
static void cool_fault_run_hook(const struct timespec *entry, int cls) {
    int64_t limit = __atomic_load_n(&cool_fault_limit_ms, __ATOMIC_SEQ_CST);
    int64_t arrival = limit < COOL_F_ARRIVAL_MS ? limit : COOL_F_ARRIVAL_MS;
    struct timespec arrive_by = cool_fault_after(*entry, arrival);
    struct timespec done_by = cool_fault_after(*entry, limit);
    if (cls == COOL_F_OOM) {
        cool_fault_reserve_release();
    }
    pthread_mutex_lock(&cool_fault_mu);
    __atomic_store_n(&cool_fault_state, COOL_FS_HOOK, __ATOMIC_SEQ_CST);
    pthread_cond_broadcast(&cool_fault_cv);
    while (!cool_fault_arrived) {
        if (pthread_cond_timedwait(&cool_fault_cv, &cool_fault_mu, &arrive_by) != 0) {
            break;
        }
    }
    if (!cool_fault_arrived) {
        __atomic_store_n(&cool_fault_state, COOL_FS_ENDING, __ATOMIC_SEQ_CST);
        pthread_mutex_unlock(&cool_fault_mu);
        cool_fault_waited_out("no fault waiter arrived within", arrival);
        return;
    }
    while (__atomic_load_n(&cool_fault_state, __ATOMIC_SEQ_CST) != COOL_FS_DONE) {
        if (pthread_cond_timedwait(&cool_fault_cv, &cool_fault_mu, &done_by) == 0) {
            continue;
        }
        if (__atomic_load_n(&cool_fault_state, __ATOMIC_SEQ_CST) == COOL_FS_DONE) {
            break;
        }
        __atomic_store_n(&cool_fault_state, COOL_FS_ENDING, __ATOMIC_SEQ_CST);
        pthread_mutex_unlock(&cool_fault_mu);
        cool_fault_waited_out("the fault hook ran past its limit of", limit);
        return;
    }
    pthread_mutex_unlock(&cool_fault_mu);
}
#endif

/* Moves the state from idle or claimed to faulting. Answers 1 with the state it
   left in *prev for the winner, 0 for a thread a fault came before. */
static int cool_fault_win(int *prev) {
    int s = __atomic_load_n(&cool_fault_state, __ATOMIC_SEQ_CST);
    while (s <= COOL_FS_CLAIMED) {
        if (__atomic_compare_exchange_n(&cool_fault_state, &s, COOL_FS_FAULTING, 0, __ATOMIC_SEQ_CST,
                                        __ATOMIC_SEQ_CST)) {
            *prev = s;
            return 1;
        }
    }
    return 0;
}

/* The funnel, steps 1 to 9 above, for a text formatted from fmt and ap, or for the n
   bytes at bytes when fmt is null. */
__attribute__((noreturn)) static void cool_fault_enter(int cls, const char *loc, const char *bytes, int64_t n,
                                                       const char *fmt, va_list *ap) {
    struct timespec entry;
    clock_gettime(CLOCK_MONOTONIC, &entry);
    cool_fault_unhold();
    if (!loc) {
        loc = cool_fault_site();
    }
    int prev = COOL_FS_IDLE;
    if (!cool_fault_win(&prev)) {
        cool_fault_lost(loc, bytes, n, fmt, ap);
    }
    int status = COOL_F_STATUS_BASE + cls;
    __atomic_store_n(&cool_fault_first_status, status, __ATOMIC_SEQ_CST);
    cool_fault_rec.cls = cls;
    cool_fault_rec.status = status;
    cool_fault_rec.text_len = (int64_t)cool_fault_text(cool_fault_rec.text, COOL_F_TEXT_CAP, bytes, n, fmt, ap);
    size_t loc_len = loc ? strlen(loc) : 0;
    if (loc_len >= COOL_F_LOC_CAP) {
        loc_len = COOL_F_LOC_CAP - 1;
    }
    if (loc_len > 0) {
        memcpy(cool_fault_rec.loc, loc, loc_len);
    }
    cool_fault_rec.loc[loc_len] = 0;
    cool_fault_rec.loc_len = (int64_t)loc_len;
    __atomic_store_n(&cool_fault_rec_ready, 1, __ATOMIC_RELEASE);
    cool_fault_flush_try();
    size_t len = cool_fault_compose(cool_fault_rec.line, COOL_F_LINE_CAP, cool_fault_rec.text,
                                    (size_t)cool_fault_rec.text_len, cool_fault_rec.loc, NULL);
    cool_fault_write(cool_fault_rec.line, len);
    cool_fault_run_actions();
#ifdef COOL_FAULT_HOOK
    if (prev == COOL_FS_CLAIMED) {
        cool_fault_run_hook(&entry, cls);
    }
#else
    (void)prev;
#endif
    cool_fault_end(status);
}

void cool_fault(int cls, const char *loc, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    if (cls < 1 || cls > COOL_F_CLASSES) {
        cls = COOL_F_INTERNAL;
    }
    cool_fault_enter(cls, loc, NULL, 0, fmt, &ap);
}

/** The fault entry the standard library calls: a fault of class cls whose text is
 *  the n bytes at text, with no location. A class outside the table is Internal. */
__attribute__((noreturn)) void cool_std_fault(int64_t cls, const char *text, int64_t n) {
    int c = cls >= 1 && cls <= COOL_F_CLASSES ? (int)cls : COOL_F_INTERNAL;
    cool_fault_enter(c, NULL, text, text ? n : 0, NULL, NULL);
}

/** The exit status of a fault of class cls, 100 plus the class number, or -1 for a
 *  number outside the table. */
int64_t cool_fault_status_of(int64_t cls) {
    if (cls < 1 || cls > COOL_F_CLASSES) {
        return -1;
    }
    return COOL_F_STATUS_BASE + cls;
}

/** The first fault's status, location, and text, read in place from its record: 0
 *  and empty texts before the record is whole. Each text ends in a NUL and stays
 *  until the process ends. */
int64_t cool_fault_info_status(void) {
    return __atomic_load_n(&cool_fault_rec_ready, __ATOMIC_ACQUIRE) ? cool_fault_rec.status : 0;
}

const char *cool_fault_info_loc(void) {
    return __atomic_load_n(&cool_fault_rec_ready, __ATOMIC_ACQUIRE) ? cool_fault_rec.loc : "";
}

int64_t cool_fault_info_loc_len(void) {
    return __atomic_load_n(&cool_fault_rec_ready, __ATOMIC_ACQUIRE) ? cool_fault_rec.loc_len : 0;
}

const char *cool_fault_info_text(void) {
    return __atomic_load_n(&cool_fault_rec_ready, __ATOMIC_ACQUIRE) ? cool_fault_rec.text : "";
}

int64_t cool_fault_info_text_len(void) {
    return __atomic_load_n(&cool_fault_rec_ready, __ATOMIC_ACQUIRE) ? cool_fault_rec.text_len : 0;
}

void cool_proc_exit(int64_t code) {
    int status = (int)(code & 255);
    if (__atomic_load_n(&cool_fault_state, __ATOMIC_SEQ_CST) <= COOL_FS_CLAIMED) {
        fflush(stdout);
        cool_fault_clean_exit_fn(status);
        __builtin_trap();
    }
#ifdef COOL_FAULT_NATIVE
    if (cool_fault_on_hook_thread()) {
        cool_fault_flush_try();
        cool_fault_exit_fn(status);
        __builtin_trap();
    }
#endif
    cool_fault_park();
}

#ifdef COOL_FAULT_HOOK
/* The waiter thread's key destructor, run as its thread ends: the hook is done. */
static void cool_fault_waiter_gone(void *v) {
    (void)v;
    pthread_mutex_lock(&cool_fault_mu);
    if (__atomic_load_n(&cool_fault_state, __ATOMIC_SEQ_CST) == COOL_FS_HOOK) {
        __atomic_store_n(&cool_fault_state, COOL_FS_DONE, __ATOMIC_SEQ_CST);
        pthread_cond_broadcast(&cool_fault_cv);
    }
    pthread_mutex_unlock(&cool_fault_mu);
}

/* The atexit guard. Before any fault it does nothing. During one, the hook's thread
   leaving through exit, main returning when main is the waiter, marks the hook
   done; every caller then parks, so the funnel ends the process with the class
   status instead of exit ending it with another. Registered at startup and again by
   the claim, and safe to run twice. */
static void cool_fault_exit_guard(void *v) {
    (void)v;
    if (__atomic_load_n(&cool_fault_state, __ATOMIC_SEQ_CST) <= COOL_FS_CLAIMED) {
        return;
    }
    if (cool_fault_on_hook_thread()) {
        cool_fault_waiter_gone(NULL);
    }
    cool_fault_park();
}

/* atexit's own entry in the C library. glibc's atexit is a wrapper in
   libc_nonshared.a that reads __dso_handle, which only the start files define, and
   a library build's trial link is made without them; a null handle registers for
   the whole program, as atexit does. */
extern int __cxa_atexit(void (*fn)(void *), void *arg, void *dso);

/* Registers the guard, answering 0 when it is registered. */
static int cool_fault_guard_exit(void) {
    return __cxa_atexit(cool_fault_exit_guard, NULL, NULL);
}

/* One time setup: the monotonic condvar, the waiter's key, and the startup atexit
   guard. cool_fault_ready stays 0 when the condvar, the key, or the guard cannot be
   made, and the claim then answers its setup failure. */
static void cool_fault_setup(void) {
    pthread_condattr_t ca;
    if (pthread_condattr_init(&ca) != 0) {
        return;
    }
    int rc = pthread_condattr_setclock(&ca, CLOCK_MONOTONIC);
    if (rc == 0) {
        rc = pthread_cond_init(&cool_fault_cv, &ca);
    }
    pthread_condattr_destroy(&ca);
    if (rc != 0 || pthread_key_create(&cool_fault_key, cool_fault_waiter_gone) != 0) {
        return;
    }
    if (cool_fault_guard_exit() != 0) {
        return;
    }
    cool_fault_ready = 1;
}

/* Reads DUSK_FAULT and sets the hook machinery up, once, from fault.c's
   constructor. */
static void cool_fault_startup(void) {
    const char *mode = getenv("DUSK_FAULT");
    if (mode && mode[0]) {
        if (strcmp(mode, "abort") == 0) {
            cool_fault_abort_mode = 1;
        } else {
            fprintf(stderr, "dusk: DUSK_FAULT '%s' names no fault mode; set it to abort for SIGABRT and a core file, or unset it\n", mode);
        }
    }
    pthread_once(&cool_fault_once, cool_fault_setup);
}

/* Allocates and frees a small block on the calling thread, through malloc and
   through the generational heap, so the thread's malloc arena and the heap's small
   class exist before any fault. A hook whose thread had never allocated would make
   its arena at the worst time, under a tight address space limit. */
static void cool_fault_warm(void) {
    void *volatile p = malloc(64);
    free(p);
    void *g = cool_gen_alloc(64);
    if (g) {
        cool_gen_free(g);
    }
}
#endif

/** Claims the fault hook with a limit of limit_ms milliseconds, measured from a
 *  fault's entry. Answers a token above 0 for cool_fault_wait; 0 when the hook is
 *  already claimed; -1 off a native target; -2 for a limit outside 1 to 600000;
 *  -3 when the runtime could not make its condvar or key; -4 in a library build.
 *  A claim that meets a fault already ending the process parks. */
int64_t cool_fault_claim(int64_t limit_ms) {
#if !defined(COOL_FAULT_NATIVE)
    (void)limit_ms;
    return -1;
#elif !defined(COOL_FAULT_HOOK)
    (void)limit_ms;
    return -4;
#else
    if (limit_ms < 1 || limit_ms > COOL_F_LIMIT_MAX) {
        return -2;
    }
    pthread_once(&cool_fault_once, cool_fault_setup);
    if (!cool_fault_ready) {
        return -3;
    }
    pthread_mutex_lock(&cool_fault_mu);
    int s = __atomic_load_n(&cool_fault_state, __ATOMIC_SEQ_CST);
    if (s == COOL_FS_CLAIMED) {
        pthread_mutex_unlock(&cool_fault_mu);
        return 0;
    }
    if (s != COOL_FS_IDLE) {
        pthread_mutex_unlock(&cool_fault_mu);
        cool_fault_park();
    }
    void *r = mmap(NULL, COOL_F_RESERVE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    __atomic_store_n(&cool_fault_reserve, r == MAP_FAILED ? NULL : r, __ATOMIC_SEQ_CST);
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    uint64_t mix = (uint64_t)now.tv_sec * 1000000007ULL ^ (uint64_t)now.tv_nsec ^ ((uint64_t)getpid() << 32);
    int64_t token = (int64_t)((mix & 0x3fffffffffffffffULL) | 1ULL);
    __atomic_store_n(&cool_fault_limit_ms, limit_ms, __ATOMIC_SEQ_CST);
    __atomic_store_n(&cool_fault_token, token, __ATOMIC_SEQ_CST);
    /* A second registration runs the guard ahead of the exit handlers added since
       startup; the startup one stands if this one cannot be made. */
    (void)cool_fault_guard_exit();
    if (!__atomic_compare_exchange_n(&cool_fault_state, &s, COOL_FS_CLAIMED, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) {
        pthread_mutex_unlock(&cool_fault_mu);
        cool_fault_park();
    }
    pthread_mutex_unlock(&cool_fault_mu);
    return token;
#endif
}

/** Waits on the calling thread for the first fault after cool_fault_claim, and makes
 *  this thread the hook's: answers the fault's class, 1 to 18, once the funnel
 *  releases it, or -1 for a token the claim did not answer, -2 when a waiter already
 *  waits, -3 on a pool worker. A waiter that arrives after the funnel stopped
 *  waiting for it parks. */
int64_t cool_fault_wait(int64_t token) {
#if !defined(COOL_FAULT_HOOK)
    (void)token;
    return -1;
#else
    if (token <= 0 || token != __atomic_load_n(&cool_fault_token, __ATOMIC_SEQ_CST)) {
        return -1;
    }
    if (cool_fault_on_pool_worker()) {
        return -3;
    }
    cool_fault_warm();
    pthread_mutex_lock(&cool_fault_mu);
    if (__atomic_load_n(&cool_fault_waiter_known, __ATOMIC_ACQUIRE)) {
        pthread_mutex_unlock(&cool_fault_mu);
        return -2;
    }
    if (__atomic_load_n(&cool_fault_state, __ATOMIC_SEQ_CST) >= COOL_FS_ENDING) {
        pthread_mutex_unlock(&cool_fault_mu);
        cool_fault_park();
    }
    cool_fault_waiter = pthread_self();
    __atomic_store_n(&cool_fault_waiter_known, 1, __ATOMIC_RELEASE);
    pthread_setspecific(cool_fault_key, &cool_fault_rec);
    cool_fault_gauge(-1);
    cool_fault_arrived = 1;
    pthread_cond_broadcast(&cool_fault_cv);
    while (__atomic_load_n(&cool_fault_state, __ATOMIC_SEQ_CST) < COOL_FS_HOOK) {
        pthread_cond_wait(&cool_fault_cv, &cool_fault_mu);
    }
    pthread_mutex_unlock(&cool_fault_mu);
    cool_fault_gauge(1);
    return cool_fault_rec.cls;
#endif
}

#endif
