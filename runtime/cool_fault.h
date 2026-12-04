/* cool_fault.h: the fault funnel's interface, for every runtime source that raises a
   fault or takes part in one. A fault is a misuse the runtime catches and the
   program cannot continue past, a stale pointer, an index out of bounds, memory
   gone. Every one ends the process through cool_fault, which writes the named line,
   runs the runtime's own fault actions, lets a claimed hook run on a thread of the
   program's own under a time limit, and then ends the process with the status of
   the fault's class. The body lives in fault_impl.h, compiled once, by fault.c. */

#ifndef COOL_FAULT_H
#define COOL_FAULT_H

#include <pthread.h>
#include <stdint.h>

/* The fault classes, numbered as std.fault's FaultClass variants plus one. The
   class's exit status is 100 plus its number, 101 to 118, clear of the shell's 126,
   127, and 128 plus a signal, and of sysexits' 64 to 78. Sealed, Region,
   AllocRefused, and Hardware are reserved: nothing raises them yet, so a later
   raise adds no variant. */
enum {
    COOL_F_BOUNDS = 1,
    COOL_F_NULL = 2,
    COOL_F_STALE = 3,
    COOL_F_DOUBLE_FREE = 4,
    COOL_F_BAD_FREE = 5,
    COOL_F_SHIFT = 6,
    COOL_F_EMPTY_CALL = 7,
    COOL_F_ARITHMETIC = 8,
    COOL_F_OOM = 9,
    COOL_F_CBOUNDARY = 10,
    COOL_F_ASYNC = 11,
    COOL_F_THREAD = 12,
    COOL_F_CONTRACT = 13,
    COOL_F_SEALED = 14,
    COOL_F_REGION = 15,
    COOL_F_ALLOC_REFUSED = 16,
    COOL_F_INTERNAL = 17,
    COOL_F_HARDWARE = 18
};

#define COOL_F_CLASSES 18
#define COOL_F_STATUS_BASE 100

/* Ends the process for a fault of class cls. The line is "fatal: " plus the text
   fmt formats, cut to 1023 bytes, plus " at " and loc when loc is not null, cut to
   511, plus a newline; a cut never splits a UTF-8 sequence. Never returns, whatever
   the C library's exit functions do: the last statements are an exit and a trap. A
   fault raised while holding a runtime mutex the caller can name unlocks it first;
   a deep callee that cannot uses cool_fault_hold. A fault site must fault before it
   writes anything its lock guards, since the funnel unlocks the lock for the hook. */
__attribute__((noreturn, format(printf, 3, 4))) void cool_fault(int cls, const char *loc, const char *fmt, ...);

/* The held lock list, for a deep callee that may fault under a mutex its caller
   took: hold before the code that may fault, release after it. The funnel unlocks
   every mutex on the faulting thread's list, newest first, before anything else, so
   the hook never waits on a lock the parked thread still holds. Up to four per
   thread are kept; a hold past four is counted and not kept, so the funnel leaves
   that one locked. A release takes its mutex off the kept list wherever it sits,
   so holds need not nest. */
void cool_fault_hold(pthread_mutex_t *m);
void cool_fault_release(pthread_mutex_t *m);

/* The runtime's own fault actions: up to eight C functions the funnel calls, in the
   order they were added, after the line and before the hook, a raw terminal's
   restore among them. Each must be async signal safe and must not take a lock, and
   its argument must live until the process ends, since an action removed while a
   fault starts may still run once. A fault inside an action writes its line and
   ends the process with the first fault's status. cool_fault_action_add answers an
   id above 0 for cool_fault_action_remove, or -1 for a null function or when all
   eight are taken; removing an id twice, or one already gone, does nothing. */
int cool_fault_action_add(void (*fn)(void *), void *arg);
void cool_fault_action_remove(int id);

/* Ends the process with code & 255, the kernel's own truncation, after flushing
   stdout. Outside a fault it commits the process to this exit first, as the exit
   guard does, so a fault that comes after it on another thread parks without a
   line. During a fault, from the fault hook's thread within its limit it ends the
   process at once with that status, under DUSK_FAULT=abort too, and past the limit
   or from any other thread it parks, so the process ends with the fault's status
   instead. */
__attribute__((noreturn)) void cool_proc_exit(int64_t code);

#endif
