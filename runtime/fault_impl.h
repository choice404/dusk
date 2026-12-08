/* fault_impl.h: the fault funnel, the one path every fault takes to end the
   process, and the fault hook a program may claim. Compiled once per link: by
   fault.c on a native target, and by wasm_shim.c in the wasm playground, which
   links runtime.c and wasm_shim.c alone and whose faults write their line and
   trap. Not a standalone header: the including file defines _GNU_SOURCE first on a
   native target.

   The funnel, cool_fault and the std entry cool_std_fault:

     1. Unlock every mutex on this thread's held lock list, newest first.
     2. Move the state from idle or claimed to faulting, or from exiting when this
        thread is the one exiting. A thread that loses to an exit already under way
        parks for good without a line. One that loses to an earlier fault writes its
        own line from a stack buffer and parks for good, unless it is the hook's
        thread or the funnel's own, which add " (inside the fault hook)" or
        " (inside a fault action)" and end the process at once with the first
        fault's status.
     3. The winner writes the class, the status, the location, and the text into the
        static record, which the hook later reads in place.
     4. Write the line, "fatal: <text>[ at <loc>]", with write(2), then flush stdout
        when its descriptor has room within a quarter second and no other thread
        holds its lock, never waiting on the lock. The quarter second is the fault's
        in all: the flush in step 9 waits only for what this one left. Note the time
        on CLOCK_MONOTONIC after it, which the hook's waits are measured from, so a
        stopped reader spends none of the hook's limit.
     5. Run the runtime's fault actions in the order they were added.
     6. A library build aborts here; the wasm build traps.
     7. With no hook claimed, end the process.
     8. With one claimed: release the reserve for an out of memory fault, release the
        waiter, and wait for it to arrive, at most the smaller of the limit and one
        second from that time, then for its thread to finish, until that time plus
        the limit. Either wait running out writes its own line.
     9. Flush stdout again the same way, for the hook's own prints, waiting at most
        for what step 4 left of the quarter second, then _exit with the class status,
        or abort under DUSK_FAULT=abort. A trap follows either call, so a program
        whose C source defines its own _exit or abort still cannot make a fault
        return.

   An exit commits too. The exit guard, the first to run of the program's exit
   handlers, and cool_proc_exit move the state from idle or claimed to exiting, so a
   fault that comes after it on another thread parks without a line and the process
   ends with the exit's status, while a fault on the exiting thread itself still
   writes its line and ends with its class status. Every run is either a fault first,
   ending with the class status, or an exit first, with no fault line. During a fault
   every other way out parks the thread that takes it: exit, a return from main
   included, through the guard, and cool_proc_exit from any thread but the hook's.
   So the process ends with the class status, or with the status the hook's thread
   hands cool_proc_exit within its limit, and never with another. */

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
#include <poll.h>
#include <sys/mman.h>
#define COOL_FAULT_NATIVE 1
#endif

/* The hook exists natively outside a library build. A library's host owns the
   process, so a fault there writes its line and aborts, and nothing can be claimed;
   the wasm build has one thread and traps. */
#if defined(COOL_FAULT_NATIVE) && !defined(COOL_LIB_BUILD)
#define COOL_FAULT_HOOK 1
#endif

/* The fault state, one word every thread reads and moves with atomics. The order
   matters: a waiter waits while the state is below hook. */
#define COOL_FS_IDLE 0     /* no fault and no hook claimed */
#define COOL_FS_CLAIMED 1  /* a hook is claimed and no fault has come */
#define COOL_FS_EXITING 2  /* a thread committed the process to its exit */
#define COOL_FS_FAULTING 3 /* the first fault writes its line and runs the actions */
#define COOL_FS_HOOK 4     /* the waiter is released to run the hook */
#define COOL_FS_DONE 5     /* the hook's thread is finished */
#define COOL_FS_ENDING 6   /* the end is taken: the funnel's after a wait ran out, or
                              the hook's own through cool_proc_exit */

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
static int cool_fault_claimed = 0;

/* Whether the calling thread won the first fault, so a fault inside the funnel's
   own work ends the process rather than parking the one thread that would end it,
   and whether it committed the process to its exit. */
static _Thread_local int cool_fault_on_winner = 0;
static _Thread_local int cool_fault_exiter = 0;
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

/* The held lock list: the kept mutexes, oldest first, and the count of holds past
   the cap, which are counted and not kept. */
static _Thread_local pthread_mutex_t *cool_fault_held[COOL_F_HELD_CAP];
static _Thread_local int cool_fault_held_n = 0;
static _Thread_local int cool_fault_held_over = 0;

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

/* The innermost call site of the program's own files, heap_sites.h's in runtime.c,
   null outside a --heap-sites build or on an empty stack. */
extern const char *cool_site_top(void);

/* The location a fault with none of its own names: the innermost call site of the
   program's own files under --heap-sites, else none. */
static const char *cool_fault_site(void) {
    return cool_site_top();
}

#ifdef COOL_FAULT_HOOK
/* thread.c's count of spawned threads parked as the waiter, moved with a kick of
   the event loop, and its pool worker query. */
extern void cool_fault_waiter_parked(int64_t delta);
extern int64_t cool_thread_on_pool_worker(void);

/* Marks the calling thread parked (delta 1) or released (delta -1) around the wait,
   so a spawned waiter does not keep the event loop's deadlock check from firing;
   the live thread gauge signal_block reads is left alone. Called with no fault lock
   held, since the loop kick takes the loop's mutex. */
static void cool_fault_gauge(int64_t delta) {
    cool_fault_waiter_parked(delta);
}

/* Whether the calling thread runs pool tasks, which fault_wait refuses, since a
   worker parked for good would stall every later task and the pool's shutdown. */
static int cool_fault_on_pool_worker(void) {
    return cool_thread_on_pool_worker() != 0;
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

#ifdef COOL_FAULT_NATIVE
/* The longest the funnel waits for room on descriptor 1, in milliseconds, across
   every flush of one fault together */
#define COOL_FAULT_FLUSH_WAIT_MS 250

/* What is left of that wait. The flush before the hook spends it and the flush after
   the hook gets the rest, so a reader that stopped costs the process one wait, not
   one per flush */
static int64_t cool_fault_flush_budget_ms = COOL_FAULT_FLUSH_WAIT_MS;

/* Milliseconds on CLOCK_MONOTONIC */
static int64_t cool_fault_now_ms(void) {
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (int64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

/* Whether descriptor 1 takes a write within wait_ms, so a slow reader that drains the
   pipe gets the buffered lines; *spent_ms is how long the answer took. A pipe whose
   reader stopped, or a terminal held by flow control, answers no once the wait runs
   out, and an interrupted poll waits only for what is left of it. */
static int cool_fault_stdout_room(int64_t wait_ms, int64_t *spent_ms) {
    int64_t start = cool_fault_now_ms();
    struct pollfd p;
    p.fd = 1;
    p.events = POLLOUT;
    p.revents = 0;
    int rc;
    do {
        int64_t left = wait_ms - (cool_fault_now_ms() - start);
        rc = poll(&p, 1, left > 0 ? (int)left : 0);
    } while (rc < 0 && errno == EINTR);
    *spent_ms = cool_fault_now_ms() - start;
    return rc == 1 && (p.revents & POLLOUT) && !(p.revents & (POLLERR | POLLNVAL));
}
#endif

/* Flushes stdout when its descriptor has room within what is left of the fault's
   quarter second and no other thread holds its lock: a thread blocked writing a full
   pipe holds it, a reader that stopped leaves the pipe full, and the funnel must never
   wait on either for longer than that in all. A pipe with room takes at least a page,
   more than stdio holds for a pipe, so the flush does not wait. The lock is
   recursive, so a flush under it is legal. */
static void cool_fault_flush_try(void) {
#ifdef COOL_FAULT_NATIVE
    int64_t budget = __atomic_load_n(&cool_fault_flush_budget_ms, __ATOMIC_SEQ_CST);
    int64_t spent = 0;
    int room = cool_fault_stdout_room(budget > 0 ? budget : 0, &spent);
    __atomic_fetch_sub(&cool_fault_flush_budget_ms, spent, __ATOMIC_SEQ_CST);
    if (!room) {
        return;
    }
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

/* The length of the first len bytes of a cut text without a UTF-8 sequence the cut
   split at its end, so a text that was valid UTF-8 stays valid after the cut. */
static size_t cool_fault_utf8_trim(const char *s, size_t len) {
    size_t i = len;
    size_t back = 0;
    while (i > 0 && back < 4) {
        unsigned char c = (unsigned char)s[i - 1];
        if ((c & 0xC0) != 0x80) {
            size_t need = c < 0x80 ? 1 : (c & 0xE0) == 0xC0 ? 2 : (c & 0xF0) == 0xE0 ? 3 : (c & 0xF8) == 0xF0 ? 4 : 1;
            return back + 1 < need ? i - 1 : len;
        }
        i--;
        back++;
    }
    return len;
}

/* Appends up to n bytes of src to line, never past limit, cutting before a UTF-8
   sequence the limit would split. */
static void cool_fault_put(char *line, size_t limit, size_t *used, const char *src, size_t n) {
    if (*used >= limit) {
        return;
    }
    size_t room = limit - *used;
    if (n > room) {
        n = cool_fault_utf8_trim(src, room);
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
   else the n bytes at bytes, cut to fit cap before any UTF-8 sequence the cut would
   split. Answers its length. */
static size_t cool_fault_text(char *dst, size_t cap, const char *bytes, int64_t n, const char *fmt, va_list *ap) {
    size_t len = 0;
    if (fmt) {
        int w = vsnprintf(dst, cap, fmt, *ap);
        len = w < 0 ? 0 : (size_t)w;
        if (len >= cap) {
            len = cool_fault_utf8_trim(dst, cap - 1);
        }
    } else if (bytes && n > 0) {
        len = (uint64_t)n <= (uint64_t)(cap - 1) ? (size_t)n : cool_fault_utf8_trim(bytes, cap - 1);
        memcpy(dst, bytes, len);
    }
    dst[len] = 0;
    return len;
}

/* Unlocks every mutex on this thread's held list, newest first. */
static void cool_fault_unhold(void) {
    for (int i = cool_fault_held_n - 1; i >= 0; i--) {
        pthread_mutex_unlock(cool_fault_held[i]);
    }
    cool_fault_held_n = 0;
    cool_fault_held_over = 0;
}

void cool_fault_hold(pthread_mutex_t *m) {
    if (cool_fault_held_n < COOL_F_HELD_CAP) {
        cool_fault_held[cool_fault_held_n++] = m;
        return;
    }
    cool_fault_held_over++;
}

/* Removes m from the kept list, newest first, so a release out of order never
   leaves a mutex the thread gave up on the list; a release of one not kept takes a
   hold off the count past the cap. */
void cool_fault_release(pthread_mutex_t *m) {
    int n = cool_fault_held_n;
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
    if (cool_fault_held_over > 0) {
        cool_fault_held_over--;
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
   lock, so an action never runs with it held. An action removed after the copy may
   still run once, which is why an action's argument must live until the process
   ends. */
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

/* A fault on a thread that lost the state, seen as the state it lost to. Under an
   exit another thread committed it parks without a line, so the exit's status
   stands alone. After an earlier fault it writes its own line and parks, or on the
   hook's thread or the funnel's own it ends the process with the first fault's
   status, since parking either would leave nothing to end it. */
__attribute__((noreturn)) static void cool_fault_lost(int seen, const char *loc, const char *bytes, int64_t n,
                                                      const char *fmt, va_list *ap) {
    if (seen == COOL_FS_EXITING) {
        cool_fault_park();
    }
    char text[COOL_F_LOST_TEXT];
    char line[COOL_F_LOST_LINE];
    size_t text_len = cool_fault_text(text, sizeof text, bytes, n, fmt, ap);
    const char *suffix = NULL;
    if (cool_fault_on_hook_thread()) {
        suffix = " (inside the fault hook)";
    } else if (cool_fault_on_winner) {
        suffix = " (inside a fault action)";
    }
    size_t len = cool_fault_compose(line, sizeof line, text, text_len, loc, suffix);
    cool_fault_write(line, len);
    if (suffix) {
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

/* Waits on the fault condvar until the CLOCK_MONOTONIC deadline, answering 0 on a
   wake and nonzero once the deadline passed. Darwin has no pthread_condattr_setclock,
   so there the condvar keeps the realtime clock and each wait converts the time left;
   that branch is written and not yet tested. */
static int cool_fault_timedwait(const struct timespec *deadline) {
#if defined(__APPLE__)
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    int64_t left_ns = ((int64_t)deadline->tv_sec - (int64_t)now.tv_sec) * 1000000000LL
        + ((int64_t)deadline->tv_nsec - (int64_t)now.tv_nsec);
    if (left_ns <= 0) {
        return ETIMEDOUT;
    }
    struct timespec real;
    clock_gettime(CLOCK_REALTIME, &real);
    real = cool_fault_after(real, left_ns / 1000000);
    return pthread_cond_timedwait(&cool_fault_cv, &cool_fault_mu, &real);
#else
    return pthread_cond_timedwait(&cool_fault_cv, &cool_fault_mu, deadline);
#endif
}

/* Moves the state from hook to ending, taking the end of the process. Answers 1 for
   the taker; 0 when the hook is already done or the end was taken first. */
static int cool_fault_take_end(void) {
    int s = COOL_FS_HOOK;
    return __atomic_compare_exchange_n(&cool_fault_state, &s, COOL_FS_ENDING, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
}

/* Step 8: releases the waiter and waits for it to arrive and then to finish, each
   wait measured from start, the moment after the fault's first flush of stdout.
   Returns once the hook is done or a wait ran out, the state then done or ending.
   When the hook's thread took the end itself through cool_proc_exit, the funnel
   parks and that thread's _exit ends the process. */
static void cool_fault_run_hook(const struct timespec *start, int cls) {
    int64_t limit = __atomic_load_n(&cool_fault_limit_ms, __ATOMIC_SEQ_CST);
    int64_t arrival = limit < COOL_F_ARRIVAL_MS ? limit : COOL_F_ARRIVAL_MS;
    struct timespec arrive_by = cool_fault_after(*start, arrival);
    struct timespec done_by = cool_fault_after(*start, limit);
    if (cls == COOL_F_OOM) {
        cool_fault_reserve_release();
    }
    pthread_mutex_lock(&cool_fault_mu);
    __atomic_store_n(&cool_fault_state, COOL_FS_HOOK, __ATOMIC_SEQ_CST);
    pthread_cond_broadcast(&cool_fault_cv);
    while (!cool_fault_arrived) {
        if (cool_fault_timedwait(&arrive_by) != 0) {
            break;
        }
    }
    if (!cool_fault_arrived) {
        __atomic_store_n(&cool_fault_state, COOL_FS_ENDING, __ATOMIC_SEQ_CST);
        pthread_mutex_unlock(&cool_fault_mu);
        cool_fault_waited_out("no fault waiter arrived within", arrival);
        return;
    }
    for (;;) {
        int s = __atomic_load_n(&cool_fault_state, __ATOMIC_SEQ_CST);
        if (s == COOL_FS_DONE) {
            break;
        }
        if (s == COOL_FS_ENDING) {
            pthread_mutex_unlock(&cool_fault_mu);
            cool_fault_park();
        }
        if (cool_fault_timedwait(&done_by) == 0) {
            continue;
        }
        if (cool_fault_take_end()) {
            pthread_mutex_unlock(&cool_fault_mu);
            cool_fault_waited_out("the fault hook ran past its limit of", limit);
            return;
        }
    }
    pthread_mutex_unlock(&cool_fault_mu);
}
#endif

/* Moves the state from idle or claimed to faulting, or from exiting when the calling
   thread is the one exiting. Answers 1 for the winner, with *prev claimed when a
   hook waits; 0 for a thread an earlier fault or another thread's exit came before,
   with the state it lost to in *prev. */
static int cool_fault_win(int *prev) {
    int s = __atomic_load_n(&cool_fault_state, __ATOMIC_SEQ_CST);
    for (;;) {
        int mine = s <= COOL_FS_CLAIMED || (s == COOL_FS_EXITING && cool_fault_exiter);
        if (!mine) {
            *prev = s;
            return 0;
        }
        int from = s;
        if (__atomic_compare_exchange_n(&cool_fault_state, &s, COOL_FS_FAULTING, 0, __ATOMIC_SEQ_CST,
                                        __ATOMIC_SEQ_CST)) {
            int claimed = __atomic_load_n(&cool_fault_claimed, __ATOMIC_SEQ_CST);
            *prev = from == COOL_FS_EXITING ? (claimed ? COOL_FS_CLAIMED : COOL_FS_IDLE) : from;
            cool_fault_on_winner = 1;
            return 1;
        }
    }
}

/* Commits the process to an exit by the calling thread, moving the state from idle
   or claimed to exiting. Answers 1 when this call committed it, 2 when the calling
   thread had already, and 0 when another thread's exit or a fault came first. */
static int cool_fault_commit_exit(void) {
    int s = __atomic_load_n(&cool_fault_state, __ATOMIC_SEQ_CST);
    if (s == COOL_FS_EXITING && cool_fault_exiter) {
        return 2;
    }
    while (s <= COOL_FS_CLAIMED) {
        if (__atomic_compare_exchange_n(&cool_fault_state, &s, COOL_FS_EXITING, 0, __ATOMIC_SEQ_CST,
                                        __ATOMIC_SEQ_CST)) {
            cool_fault_exiter = 1;
            return 1;
        }
    }
    return 0;
}

/* The funnel, steps 1 to 9 above, for a text formatted from fmt and ap, or for the n
   bytes at bytes when fmt is null. */
__attribute__((noreturn)) static void cool_fault_enter(int cls, const char *loc, const char *bytes, int64_t n,
                                                       const char *fmt, va_list *ap) {
    cool_fault_unhold();
    if (!loc) {
        loc = cool_fault_site();
    }
    int prev = COOL_FS_IDLE;
    if (!cool_fault_win(&prev)) {
        cool_fault_lost(prev, loc, bytes, n, fmt, ap);
    }
    int status = COOL_F_STATUS_BASE + cls;
    __atomic_store_n(&cool_fault_first_status, status, __ATOMIC_SEQ_CST);
    cool_fault_rec.cls = cls;
    cool_fault_rec.status = status;
    cool_fault_rec.text_len = (int64_t)cool_fault_text(cool_fault_rec.text, COOL_F_TEXT_CAP, bytes, n, fmt, ap);
    size_t loc_len = loc ? strlen(loc) : 0;
    if (loc_len >= COOL_F_LOC_CAP) {
        loc_len = cool_fault_utf8_trim(loc, COOL_F_LOC_CAP - 1);
    }
    if (loc_len > 0) {
        memcpy(cool_fault_rec.loc, loc, loc_len);
    }
    cool_fault_rec.loc[loc_len] = 0;
    cool_fault_rec.loc_len = (int64_t)loc_len;
    __atomic_store_n(&cool_fault_rec_ready, 1, __ATOMIC_RELEASE);
    size_t len = cool_fault_compose(cool_fault_rec.line, COOL_F_LINE_CAP, cool_fault_rec.text,
                                    (size_t)cool_fault_rec.text_len, cool_fault_rec.loc, NULL);
    cool_fault_write(cool_fault_rec.line, len);
    cool_fault_flush_try();
    /* The hook's limit runs from here, so a wait for room on stdout spends none of it */
    struct timespec flushed;
    clock_gettime(CLOCK_MONOTONIC, &flushed);
    cool_fault_run_actions();
#ifdef COOL_FAULT_HOOK
    if (prev == COOL_FS_CLAIMED) {
        cool_fault_run_hook(&flushed, cls);
    }
#else
    (void)prev;
    (void)flushed;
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
    int committed = cool_fault_commit_exit();
    if (committed == 1) {
        fflush(stdout);
        cool_fault_clean_exit_fn(status);
        __builtin_trap();
    }
#ifdef COOL_FAULT_NATIVE
    if (committed == 2) {
        /* Already exiting on this thread, from an exit handler: exit would run the
           handlers again, so the end is _exit. */
        cool_fault_flush_try();
        cool_fault_exit_fn(status);
        __builtin_trap();
    }
#endif
#ifdef COOL_FAULT_HOOK
    if (cool_fault_on_hook_thread() && cool_fault_take_end()) {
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

/* The atexit guard. Before any fault it commits the process to this exit, so a
   fault that comes after it on another thread parks without a line, and returns.
   During a fault, the hook's thread leaving through exit, main returning when main
   is the waiter, marks the hook done; every caller then parks, so the funnel ends
   the process with the class status instead of exit ending it with another. A
   thread that calls exit while another's exit is committed parks too. Registered at
   startup and again by the claim, and safe to run twice. */
static void cool_fault_exit_guard(void *v) {
    (void)v;
    if (cool_fault_commit_exit() != 0) {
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
#if defined(__APPLE__)
    /* No pthread_condattr_setclock here; cool_fault_timedwait converts instead. */
    int rc = pthread_cond_init(&cool_fault_cv, &ca);
#else
    int rc = pthread_condattr_setclock(&ca, CLOCK_MONOTONIC);
    if (rc == 0) {
        rc = pthread_cond_init(&cool_fault_cv, &ca);
    }
#endif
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

/* The answer to a claim that found the state past idle: 0 when the hook was claimed,
   during a fault too; -5 once the process is committed to an exit; and a park for a
   fault ending a process that never claimed it, which ends around the thread. */
static int64_t cool_fault_claim_refused(int s) {
    if (s == COOL_FS_CLAIMED || __atomic_load_n(&cool_fault_claimed, __ATOMIC_SEQ_CST)) {
        return 0;
    }
    if (s == COOL_FS_EXITING) {
        return -5;
    }
    cool_fault_park();
}
#endif

/** Claims the fault hook with a limit of limit_ms milliseconds, measured from a
 *  fault's entry. Answers a token above 0 for cool_fault_wait; 0 when the hook is
 *  already claimed, during a fault too; -1 off a native target; -2 for a limit
 *  outside 1 to 600000; -3 when the runtime could not make its condvar or key; -4 in
 *  a library build; -5 once the process is committed to an exit. A claim that meets
 *  a fault ending a process that never claimed the hook parks. */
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
    if (s != COOL_FS_IDLE) {
        pthread_mutex_unlock(&cool_fault_mu);
        return cool_fault_claim_refused(s);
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
        return cool_fault_claim_refused(s);
    }
    __atomic_store_n(&cool_fault_claimed, 1, __ATOMIC_SEQ_CST);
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
    // Marked before the fault lock, so the loop kick never nests inside it
    cool_fault_gauge(1);
    pthread_mutex_lock(&cool_fault_mu);
    if (__atomic_load_n(&cool_fault_waiter_known, __ATOMIC_ACQUIRE)) {
        pthread_mutex_unlock(&cool_fault_mu);
        cool_fault_gauge(-1);
        return -2;
    }
    if (__atomic_load_n(&cool_fault_state, __ATOMIC_SEQ_CST) >= COOL_FS_ENDING) {
        pthread_mutex_unlock(&cool_fault_mu);
        cool_fault_park();
    }
    cool_fault_waiter = pthread_self();
    __atomic_store_n(&cool_fault_waiter_known, 1, __ATOMIC_RELEASE);
    pthread_setspecific(cool_fault_key, &cool_fault_rec);
    cool_fault_arrived = 1;
    pthread_cond_broadcast(&cool_fault_cv);
    while (__atomic_load_n(&cool_fault_state, __ATOMIC_SEQ_CST) < COOL_FS_HOOK) {
        pthread_cond_wait(&cool_fault_cv, &cool_fault_mu);
    }
    pthread_mutex_unlock(&cool_fault_mu);
    cool_fault_gauge(-1);
    return cool_fault_rec.cls;
#endif
}

#endif
