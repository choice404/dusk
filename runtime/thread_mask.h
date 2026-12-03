/* thread_mask.h: the runtime's own threads start with every asynchronous signal
   blocked. The kernel hands a signal sent to the process to any thread that has not
   blocked it, so a runtime thread with an open mask would take a signal the program
   blocked at the top of main and act on it with its disposition, the default one
   ending the process. The report thread of a heap sites build, the reactor, the
   pool's workers, and the helper threads of a channel receive and a name lookup
   are each created through cool_thread_create_masked, so none of them takes a
   process signal, and a program's signal_block holds however many of them run.

   The synchronous fault signals stay open: the kernel raises one in the thread
   that faulted, and a blocked one ends the process with no handler run. A thread
   the program spawns keeps the mask of the thread that spawned it.

   Not a standalone source. thread.c, reactor.c, and heap_report.h include it. */
#ifndef COOL_THREAD_MASK_H
#define COOL_THREAD_MASK_H

#include <pthread.h>
#include <signal.h>

/* Fills set with every signal but the synchronous fault signals: SIGSEGV, SIGBUS,
   SIGFPE, SIGILL, SIGTRAP, and SIGABRT. */
static inline void cool_async_signals(sigset_t *set) {
    sigfillset(set);
    sigdelset(set, SIGSEGV);
    sigdelset(set, SIGBUS);
    sigdelset(set, SIGFPE);
    sigdelset(set, SIGILL);
    sigdelset(set, SIGTRAP);
    sigdelset(set, SIGABRT);
}

/* pthread_create with every asynchronous signal blocked in the new thread, which
   inherits the mask of the thread that creates it. The creating thread blocks them
   for the call and then takes its own mask back, so it ends with the mask it began
   with; a signal sent to it in between stays pending and arrives once the mask is
   restored. Returns pthread_create's answer. */
static inline int cool_thread_create_masked(pthread_t *thread, const pthread_attr_t *attr, void *(*start)(void *), void *arg) {
    sigset_t all;
    sigset_t old;
    cool_async_signals(&all);
    pthread_sigmask(SIG_SETMASK, &all, &old);
    int rc = pthread_create(thread, attr, start, arg);
    pthread_sigmask(SIG_SETMASK, &old, NULL);
    return rc;
}

#endif
