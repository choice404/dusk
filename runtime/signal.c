#define _GNU_SOURCE
/* signal.c: signals as values, the half of std.signal that lives in C. A program
   blocks the signals it means to take at the top of main, before any thread, so
   every thread inherits the mask, and then reads them from a descriptor or waits
   for one; the kernel queues a blocked signal instead of running a disposition,
   so no handler ever runs and no dusk code ever runs inside one. The file installs
   no handler of its own.

   A signal crosses as its platform number. std.signal maps its Signal variants to
   numbers through cool_sig_number and back through cool_sig_index, so a variant
   index never depends on the platform's numbering, and Other(n) passes n as is.

   The constructor runs before every other runtime constructor, at priority 101,
   and does two things before main: it takes the startup snapshot, which signals
   arrived ignored, for the children the runtime starts, and it resets SIGCHLD to
   its default when the program arrived with it ignored or with SA_NOCLDWAIT, since
   either one lets the kernel reap a child before anything can wait for it.

   Linux reads through signalfd; the BSDs and macOS through a kqueue holding an
   EVFILT_SIGNAL filter per signal, which carries no sender, so pid, uid, code, and
   status read 0 there. The kqueue branch is written to the man pages and untested. */

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#if defined(__linux__)
#include <sys/signalfd.h>
#define COOL_SIG_SIGNALFD 1
#elif defined(__APPLE__) || defined(__FreeBSD__) || defined(__NetBSD__) || defined(__OpenBSD__) || defined(__DragonFly__)
#include <sys/types.h>
#include <sys/event.h>
#include <sys/time.h>
#define COOL_SIG_KQUEUE 1
#endif

#include "handle_table.h"

extern int64_t cool_live_threads(void);
/* Weak, so a library archive that never arms a watch does not pull the reactor,
   and its constructor's SIGPIPE ignore, into a host linking only this object;
   with no reactor linked no watch can exist to remove */
extern int64_t cool_reactor_unwatch(int64_t fd) __attribute__((weak));

/* The refusals cool_sig_refusal and the set entries answer. std.signal turns each
   into its own sentence. */
#define COOL_SIG_OK 0
#define COOL_SIG_THREADS 1     /* signal_block off the main thread or after a thread */
#define COOL_SIG_UNCATCHABLE 2 /* SIGKILL or SIGSTOP */
#define COOL_SIG_REPORT 3      /* the heap report signal */
#define COOL_SIG_LIBRARY 4     /* a library does not change its host's signal policy */
#define COOL_SIG_RANGE 5       /* no signal number on this platform */
#define COOL_SIG_FAULT 6       /* a synchronous fault signal */
#define COOL_SIG_CHLD 7        /* ignoring SIGCHLD */
#define COOL_SIG_PIPE 8        /* defaulting SIGPIPE */
#define COOL_SIG_RESERVED 9    /* a number the C library keeps for its threads */
#define COOL_SIG_UNBLOCKED 11  /* a descriptor or wait signal not blocked on this thread */
#define COOL_SIG_PID 12        /* a pid no pid_t holds, which kill(2) would read as another */

/* The uses cool_sig_refusal judges a signal for. */
#define COOL_SIG_USE_MASK 0    /* a member of a set signal_block or signal_unblock takes */
#define COOL_SIG_USE_READ 1    /* a member of a set signal_fd or signal_wait takes */
#define COOL_SIG_USE_IGNORE 2
#define COOL_SIG_USE_DEFAULT 3
#define COOL_SIG_USE_SEND 4

#ifdef SIGPWR
#define COOL_SIG_PWR SIGPWR
#else
#define COOL_SIG_PWR 0
#endif

/* The platform number of each named Signal variant, in std.signal's order. A 0 is
   a signal this platform does not have. */
#define COOL_SIG_NAMED 30
static const int cool_sig_table[COOL_SIG_NAMED] = {
    SIGHUP, SIGINT, SIGQUIT, SIGILL, SIGTRAP, SIGABRT, SIGBUS, SIGFPE, SIGKILL, SIGUSR1,
    SIGSEGV, SIGUSR2, SIGPIPE, SIGALRM, SIGTERM, SIGCHLD, SIGCONT, SIGSTOP, SIGTSTP, SIGTTIN,
    SIGTTOU, SIGURG, SIGXCPU, SIGXFSZ, SIGVTALRM, SIGPROF, SIGWINCH, SIGIO, COOL_SIG_PWR, SIGSYS,
};

/* What the constructor saw: each signal ignored at startup, the main thread, and
   the heap report signal of a heap sites build. Written once before main, read only
   after. */
static unsigned char cool_sig_snap[NSIG];
static pthread_t cool_sig_main_thread;
static int cool_sig_main_known = 0;
static int cool_sig_report = 0;

/* The signals signal_block claimed and the main thread has not unblocked since. */
static pthread_mutex_t cool_sig_mu = PTHREAD_MUTEX_INITIALIZER;
static unsigned char cool_sig_claimed[NSIG];

/* A signal descriptor's entry. */
typedef struct {
    int fd;
#ifdef COOL_SIG_KQUEUE
    sigset_t set;
#endif
} cool_sigfd_entry;

static cool_htab cool_sigfd_tab = COOL_HTAB_INIT(cool_sigfd_entry);

/* Whether a number is a C library's own, the ones between the classic signals and
   SIGRTMIN, 32 and 33 under glibc, which take no handler and no mask. */
static int cool_sig_libc_reserved(int64_t n) {
#ifdef SIGRTMIN
    return n > 31 && n < SIGRTMIN;
#else
    (void)n;
    return 0;
#endif
}

/* Whether a number names a signal at all here: 1 up to SIGRTMAX where real time
   signals exist, below NSIG otherwise. */
static int cool_sig_in_range(int64_t n) {
#ifdef SIGRTMAX
    return n >= 1 && n <= SIGRTMAX && n < NSIG;
#else
    return n >= 1 && n < NSIG;
#endif
}

/* Whether a signal reports a fault in the thread that raised it. */
static int cool_sig_is_fault(int64_t n) {
    return n == SIGSEGV || n == SIGBUS || n == SIGFPE || n == SIGILL || n == SIGTRAP;
}

#ifndef COOL_LIB_BUILD
/* Whether the caller runs on the thread that ran the constructor, the one main
   runs on. */
static int cool_sig_on_main(void) {
    return cool_sig_main_known && pthread_equal(pthread_self(), cool_sig_main_thread);
}
#endif

#ifdef COOL_HEAP_SITES
/* The report signal DUSK_HEAP_SIGNAL names, read the way the heap report reads it,
   heap_report.h's cool_heap_signal_number and cool_heap_signal_usable: a number of
   up to three digits, or USR1, USR2, HUP, INT, QUIT, or TERM with or without SIG,
   and a signal a handler can take that no fault or runtime machinery raises. 0 for
   none. */
static int cool_sig_report_number(const char *spec) {
    int sig = 0;
    if (spec[0] >= '0' && spec[0] <= '9') {
        for (const char *c = spec; *c; c++) {
            if (*c < '0' || *c > '9') {
                return 0;
            }
        }
        sig = strlen(spec) > 3 ? 0 : atoi(spec);
    } else {
        const char *name = strncmp(spec, "SIG", 3) == 0 ? spec + 3 : spec;
        if (strcmp(name, "USR1") == 0) sig = SIGUSR1;
        else if (strcmp(name, "USR2") == 0) sig = SIGUSR2;
        else if (strcmp(name, "HUP") == 0) sig = SIGHUP;
        else if (strcmp(name, "INT") == 0) sig = SIGINT;
        else if (strcmp(name, "QUIT") == 0) sig = SIGQUIT;
        else if (strcmp(name, "TERM") == 0) sig = SIGTERM;
    }
    switch (sig) {
    case SIGKILL: case SIGSTOP: case SIGSEGV: case SIGBUS: case SIGFPE:
    case SIGILL: case SIGTRAP: case SIGABRT: case SIGPIPE: case SIGCHLD:
        return 0;
    default:
        if (cool_sig_libc_reserved(sig)) {
            return 0;
        }
        return sig > 0 && sig < NSIG ? sig : 0;
    }
}
#endif

/** Whether sig is one the kernel, a console, or a shutdown sends PID 1 to stop it
 *  or shut the system down: TERM, INT for ctrl-alt-del, HUP, QUIT, and PWR. As PID 1
 *  a heap sites build refuses such a signal for its report, and the refusal leaves
 *  it free for std.signal, so an init can claim it to shut down in order. One rule
 *  for both, read by the report's start in heap_report.h. */
int cool_sig_pid1_shutdown(int sig) {
#ifdef SIGPWR
    if (sig == SIGPWR) {
        return 1;
    }
#endif
    return sig == SIGTERM || sig == SIGINT || sig == SIGHUP || sig == SIGQUIT;
}

/* The startup snapshot and the SIGCHLD reset, before main and before every other
   runtime constructor, so the reactor's SIGPIPE ignore is not mistaken for a
   disposition the program arrived with. A library leaves its host's SIGCHLD alone. */
__attribute__((constructor(101))) static void cool_sig_startup(void) {
    int saved = errno;
    cool_sig_main_thread = pthread_self();
    cool_sig_main_known = 1;
    for (int s = 1; s < NSIG; s++) {
        if (s == SIGKILL || s == SIGSTOP || cool_sig_libc_reserved(s)) {
            continue;
        }
        struct sigaction sa;
        if (sigaction(s, NULL, &sa) != 0) {
            continue;
        }
        cool_sig_snap[s] = !(sa.sa_flags & SA_SIGINFO) && sa.sa_handler == SIG_IGN;
    }
#ifndef COOL_LIB_BUILD
    struct sigaction chld;
    if (sigaction(SIGCHLD, NULL, &chld) == 0) {
        int ignored = !(chld.sa_flags & SA_SIGINFO) && chld.sa_handler == SIG_IGN;
        if (ignored || (chld.sa_flags & SA_NOCLDWAIT)) {
            struct sigaction dfl;
            memset(&dfl, 0, sizeof dfl);
            dfl.sa_handler = SIG_DFL;
            sigemptyset(&dfl.sa_mask);
            sigaction(SIGCHLD, &dfl, NULL);
        }
    }
#endif
#ifdef COOL_HEAP_SITES
    const char *spec = getenv("DUSK_HEAP_SIGNAL");
    if (spec && spec[0]) {
        cool_sig_report = cool_sig_report_number(spec);
        // As PID 1 the report refuses a shutdown signal, so it is not reserved
        if (getpid() == 1 && cool_sig_pid1_shutdown(cool_sig_report)) {
            cool_sig_report = 0;
        }
    }
#endif
    errno = saved;
}

/** The platform number of a named Signal variant, 0 for one this platform does not
 *  have, and -1 for an index outside the 30 named variants. */
int64_t cool_sig_number(int64_t index) {
    if (index < 0 || index >= COOL_SIG_NAMED) {
        return -1;
    }
    return cool_sig_table[index];
}

/** The Signal variant index of a platform number: 0 to 29 for a named variant, 30,
 *  Other, for a signal no variant names, and -1 for a number that is no signal a
 *  program can use here. */
int64_t cool_sig_index(int64_t number) {
    if (!cool_sig_in_range(number) || cool_sig_libc_reserved(number)) {
        return -1;
    }
    for (int i = 0; i < COOL_SIG_NAMED; i++) {
        if (cool_sig_table[i] == number) {
            return i;
        }
    }
    return COOL_SIG_NAMED;
}

/** Why the signal numbered number cannot serve a use, or COOL_SIG_OK when it can.
 *  use is 0 for a member of a set to block or unblock, 1 for a member of a set to
 *  read from a descriptor or wait for, 2 to ignore, 3 to reset to the default, and
 *  4 to send. A read member must also be blocked on the calling thread. */
int64_t cool_sig_refusal(int64_t number, int64_t use) {
    if (!cool_sig_in_range(number)) {
        return COOL_SIG_RANGE;
    }
    if (cool_sig_libc_reserved(number)) {
        return COOL_SIG_RESERVED;
    }
    if (use == COOL_SIG_USE_SEND) {
        return COOL_SIG_OK;
    }
    if (number == SIGKILL || number == SIGSTOP) {
        return COOL_SIG_UNCATCHABLE;
    }
    if (cool_sig_report != 0 && number == cool_sig_report) {
        return COOL_SIG_REPORT;
    }
    if (use == COOL_SIG_USE_DEFAULT) {
        return number == SIGPIPE ? COOL_SIG_PIPE : COOL_SIG_OK;
    }
    if (cool_sig_is_fault(number)) {
        return COOL_SIG_FAULT;
    }
    if (use == COOL_SIG_USE_IGNORE) {
        return number == SIGCHLD ? COOL_SIG_CHLD : COOL_SIG_OK;
    }
    if (use == COOL_SIG_USE_READ) {
        sigset_t cur;
        if (pthread_sigmask(SIG_BLOCK, NULL, &cur) != 0 || sigismember(&cur, (int)number) != 1) {
            return COOL_SIG_UNBLOCKED;
        }
    }
    return COOL_SIG_OK;
}

/* Builds the set of the n numbers at nums, each judged for use. COOL_SIG_OK, or the
   first member's refusal. */
static int64_t cool_sig_build_set(const int64_t *nums, int64_t n, int64_t use, sigset_t *set) {
    sigemptyset(set);
    if (n < 0 || (n > 0 && !nums)) {
        return COOL_SIG_RANGE;
    }
    for (int64_t i = 0; i < n; i++) {
        int64_t r = cool_sig_refusal(nums[i], use);
        if (r != COOL_SIG_OK) {
            return r;
        }
        sigaddset(set, (int)nums[i]);
    }
    return COOL_SIG_OK;
}

/** Blocks (how 0) or unblocks (how 1) the n signals at nums on the calling thread.
 *  Blocking is legal only on the main thread while no spawned thread is alive, so
 *  every later thread inherits the mask; the blocked signals are then the program's
 *  claimed set. 0 on success, a refusal code, or -1 with errno. */
int64_t cool_sig_block(const int64_t *nums, int64_t n, int64_t how) {
#ifdef COOL_LIB_BUILD
    (void)nums;
    (void)n;
    (void)how;
    return COOL_SIG_LIBRARY;
#else
    sigset_t set;
    int64_t r = cool_sig_build_set(nums, n, COOL_SIG_USE_MASK, &set);
    if (r != COOL_SIG_OK) {
        return r;
    }
    if (how == 0 && (!cool_sig_on_main() || cool_live_threads() != 0)) {
        return COOL_SIG_THREADS;
    }
    pthread_mutex_lock(&cool_sig_mu);
    int rc = pthread_sigmask(how == 0 ? SIG_BLOCK : SIG_UNBLOCK, &set, NULL);
    if (rc == 0 && (how == 0 || cool_sig_on_main())) {
        for (int64_t i = 0; i < n; i++) {
            cool_sig_claimed[nums[i]] = how == 0;
        }
    }
    pthread_mutex_unlock(&cool_sig_mu);
    if (rc != 0) {
        errno = rc;
        return -1;
    }
    return COOL_SIG_OK;
#endif
}

/* Moves a descriptor that landed on 0, 1, or 2 to the first number above them,
   close on exec, since a program started with a standard stream closed gets that
   number back and would read or write the descriptor as the stream. -1 with errno
   when the move fails, the original closed either way. */
static int cool_sig_lift(int fd) {
    if (fd > 2) {
        return fd;
    }
    int moved = fcntl(fd, F_DUPFD_CLOEXEC, 3);
    int saved = errno;
    close(fd);
    errno = saved;
    return moved;
}

/** Opens a descriptor that reads the n signals at nums, close on exec and
 *  nonblocking. Every member must be blocked on the calling thread, since the
 *  kernel acts on an unblocked signal before the descriptor can see it. A handle
 *  above 0; -1 with errno; -2 a member is not blocked; -3 a member is refused. */
int64_t cool_sig_fd_open(const int64_t *nums, int64_t n) {
    sigset_t set;
    int64_t r = cool_sig_build_set(nums, n, COOL_SIG_USE_READ, &set);
    if (r == COOL_SIG_UNBLOCKED) {
        return -2;
    }
    if (r != COOL_SIG_OK || n == 0) {
        return -3;
    }
    cool_sigfd_entry e;
    memset(&e, 0, sizeof e);
#if defined(COOL_SIG_SIGNALFD)
    int fd = signalfd(-1, &set, SFD_CLOEXEC | SFD_NONBLOCK);
#elif defined(COOL_SIG_KQUEUE)
    int fd = kqueue();
    if (fd >= 0) {
        fcntl(fd, F_SETFD, FD_CLOEXEC);
        for (int64_t i = 0; i < n; i++) {
            struct kevent ev;
            EV_SET(&ev, (uintptr_t)nums[i], EVFILT_SIGNAL, EV_ADD, 0, 0, NULL);
            if (kevent(fd, &ev, 1, NULL, 0, NULL) != 0) {
                int saved = errno;
                close(fd);
                errno = saved;
                return -1;
            }
        }
    }
    e.set = set;
#else
    int fd = -1;
    errno = ENOSYS;
#endif
    if (fd < 0) {
        return -1;
    }
    fd = cool_sig_lift(fd);
    if (fd < 0) {
        return -1;
    }
    e.fd = fd;
    cool_ht_lock(&cool_sigfd_tab);
    int64_t h = cool_ht_add_locked(&cool_sigfd_tab, &e);
    cool_ht_unlock(&cool_sigfd_tab);
    if (h == 0) {
        close(fd);
        errno = ENOMEM;
        return -1;
    }
    return h;
}

/** The descriptor number behind a handle, borrowed until signal_fd_close, or -1 for a
 *  handle that is closed or was never opened. */
int64_t cool_sig_fd_number(int64_t h) {
    cool_ht_lock(&cool_sigfd_tab);
    cool_sigfd_entry *e = cool_ht_get_locked(&cool_sigfd_tab, h);
    int64_t fd = e ? e->fd : -1;
    cool_ht_unlock(&cool_sigfd_tab);
    return fd;
}

/* Fills the five words a read or a wait answers: the number, the sender's pid and
   uid, the code, and the status a SIGCHLD carries. */
static void cool_sig_fill(int64_t *out5, int64_t number, int64_t pid, int64_t uid, int64_t code, int64_t status) {
    out5[0] = number;
    out5[1] = pid;
    out5[2] = uid;
    out5[3] = code;
    out5[4] = status;
}

#ifdef COOL_SIG_KQUEUE
/* Takes one pending signal of set off the calling thread's queue, so a signal the
   kqueue reported does not stay pending and reach the program once it is
   unblocked. Only a signal still pending is taken, so this never waits. 1 when one
   was taken, 0 when sig is not in set or no longer pending. */
static int cool_sig_consume(const sigset_t *set, int sig) {
    sigset_t pend;
    if (sigpending(&pend) != 0 || sigismember(&pend, sig) != 1 || sigismember(set, sig) != 1) {
        return 0;
    }
    sigset_t one;
    sigemptyset(&one);
    sigaddset(&one, sig);
    int got = 0;
    return sigwait(&one, &got) == 0;
}

/* The lowest signal of set pending for the calling thread, or 0 for none. */
static int cool_sig_first_pending(const sigset_t *set) {
    sigset_t pend;
    if (sigpending(&pend) != 0) {
        return 0;
    }
    for (int s = 1; s < NSIG; s++) {
        if (sigismember(set, s) == 1 && sigismember(&pend, s) == 1) {
            return s;
        }
    }
    return 0;
}
#endif

/** Reads one signal from a descriptor without waiting. 1 with the five words
 *  written, 0 when none is pending, -1 with errno, and -3 for a handle that is
 *  closed or was never opened. The table lock is held across the read, so a close
 *  on another thread cannot hand the number to a new descriptor under it. */
int64_t cool_sig_read(int64_t h, int64_t *out5) {
    cool_ht_lock(&cool_sigfd_tab);
    cool_sigfd_entry *e = cool_ht_get_locked(&cool_sigfd_tab, h);
    if (!e) {
        cool_ht_unlock(&cool_sigfd_tab);
        return -3;
    }
#if defined(COOL_SIG_SIGNALFD)
    struct signalfd_siginfo si;
    ssize_t got;
    do {
        got = read(e->fd, &si, sizeof si);
    } while (got < 0 && errno == EINTR);
    int saved = errno;
    cool_ht_unlock(&cool_sigfd_tab);
    if (got < 0) {
        if (saved == EAGAIN || saved == EWOULDBLOCK) {
            return 0;
        }
        errno = saved;
        return -1;
    }
    if (got != (ssize_t)sizeof si) {
        errno = EIO;
        return -1;
    }
    cool_sig_fill(out5, si.ssi_signo, si.ssi_pid, si.ssi_uid, si.ssi_code, si.ssi_status);
    return 1;
#elif defined(COOL_SIG_KQUEUE)
    // A signal already pending when the filter was added never fires it, so the
    // queue is read first, as cool_sig_wait reads it. Such a signal does not make
    // the descriptor readable either; only a read finds it. An event the kqueue then
    // reports for a signal no longer pending, one a read here already took, is
    // skipped. Written to the man pages and untested, like the rest of this branch.
    sigset_t set = e->set;
    int first = cool_sig_first_pending(&set);
    if (first != 0 && cool_sig_consume(&set, first)) {
        cool_ht_unlock(&cool_sigfd_tab);
        cool_sig_fill(out5, first, 0, 0, 0, 0);
        return 1;
    }
    struct timespec zero = { 0, 0 };
    for (;;) {
        struct kevent ev;
        int got;
        do {
            got = kevent(e->fd, NULL, 0, &ev, 1, &zero);
        } while (got < 0 && errno == EINTR);
        if (got <= 0) {
            int saved = errno;
            cool_ht_unlock(&cool_sigfd_tab);
            errno = saved;
            return got < 0 ? -1 : 0;
        }
        if (cool_sig_consume(&set, (int)ev.ident)) {
            cool_ht_unlock(&cool_sigfd_tab);
            cool_sig_fill(out5, (int64_t)ev.ident, 0, 0, 0, 0);
            return 1;
        }
    }
#else
    (void)out5;
    cool_ht_unlock(&cool_sigfd_tab);
    errno = ENOSYS;
    return -1;
#endif
}

/** Closes a descriptor and releases its handle, removing a watch armed on it first,
 *  so an await on that watch wakes with an error. A handle that is already closed,
 *  or a copy of one, is a no op. */
void cool_sig_fd_close(int64_t h) {
    cool_ht_lock(&cool_sigfd_tab);
    cool_sigfd_entry *e = cool_ht_get_locked(&cool_sigfd_tab, h);
    if (e) {
        if (cool_reactor_unwatch) {
            cool_reactor_unwatch(e->fd);
        }
        close(e->fd);
        cool_ht_drop_locked(&cool_sigfd_tab, h);
    }
    cool_ht_unlock(&cool_sigfd_tab);
}

#if defined(COOL_SIG_SIGNALFD)
/* Whether a waited signal's pid and uid name a sender, in exactly the cases signalfd
   reads them: a kill(2), a tgkill(2), a sigqueue(3), a message queue's or an AIO
   completion's notice, and a SIGCHLD from a child. Everywhere else the siginfo union
   holds other words there, a band and a descriptor for SIGIO, a timer's id and
   overrun for a timer, so a wait answers 0 for them as a read does. */
static int cool_sig_names_sender(const siginfo_t *info) {
    int code = info->si_code;
    if (info->si_signo == SIGCHLD && code >= CLD_EXITED && code <= CLD_CONTINUED) {
        return 1;
    }
    if (code == SI_USER) {
        return 1;
    }
    return code < 0 && code != SI_TIMER && code != SI_SIGIO;
}

/* Whether a waited signal carries a child's status: a SIGCHLD from a child. */
static int cool_sig_has_status(const siginfo_t *info) {
    return info->si_signo == SIGCHLD && info->si_code >= CLD_EXITED && info->si_code <= CLD_CONTINUED;
}
#endif

/* The longest wait a timeout asks for, 2^53 milliseconds, about 285 thousand years; a
   longer one waits this long, so the deadline arithmetic below never overflows. */
#define COOL_SIG_WAIT_MAX_MS ((int64_t)1 << 53)

/* Milliseconds from now on the monotonic clock to deadline, 0 once it has passed. */
static int64_t cool_sig_left_ms(const struct timespec *deadline) {
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    int64_t ms = (int64_t)(deadline->tv_sec - now.tv_sec) * 1000 + (deadline->tv_nsec - now.tv_nsec) / 1000000;
    return ms > 0 ? ms : 0;
}

/** Waits for one of the n signals at nums, each blocked on the calling thread, for
 *  up to timeout_ms milliseconds, or with no limit when it is negative. 1 with the
 *  five words written, 0 when the time ran out, -1 with errno, -2 a member is not
 *  blocked, -3 a member is refused. An interrupted wait resumes with the time left. */
int64_t cool_sig_wait(const int64_t *nums, int64_t n, int64_t timeout_ms, int64_t *out5) {
    sigset_t set;
    int64_t r = cool_sig_build_set(nums, n, COOL_SIG_USE_READ, &set);
    if (r == COOL_SIG_UNBLOCKED) {
        return -2;
    }
    if (r != COOL_SIG_OK || n == 0) {
        return -3;
    }
    if (timeout_ms > COOL_SIG_WAIT_MAX_MS) {
        timeout_ms = COOL_SIG_WAIT_MAX_MS;
    }
    struct timespec deadline;
    clock_gettime(CLOCK_MONOTONIC, &deadline);
    if (timeout_ms > 0) {
        deadline.tv_sec += (time_t)(timeout_ms / 1000);
        deadline.tv_nsec += (long)(timeout_ms % 1000) * 1000000L;
        if (deadline.tv_nsec >= 1000000000L) {
            deadline.tv_sec += 1;
            deadline.tv_nsec -= 1000000000L;
        }
    }
#if defined(COOL_SIG_SIGNALFD)
    siginfo_t info;
    int got;
    for (;;) {
        if (timeout_ms < 0) {
            got = sigwaitinfo(&set, &info);
        } else {
            int64_t left = cool_sig_left_ms(&deadline);
            struct timespec ts = { (time_t)(left / 1000), (long)(left % 1000) * 1000000L };
            got = sigtimedwait(&set, &info, &ts);
        }
        if (got >= 0 || errno != EINTR) {
            break;
        }
    }
    if (got < 0) {
        return errno == EAGAIN ? 0 : -1;
    }
    int sender = cool_sig_names_sender(&info);
    cool_sig_fill(out5, info.si_signo, sender ? info.si_pid : 0, sender ? info.si_uid : 0, info.si_code, cool_sig_has_status(&info) ? info.si_status : 0);
    return 1;
#elif defined(COOL_SIG_KQUEUE)
    int kq = kqueue();
    if (kq < 0) {
        return -1;
    }
    for (int64_t i = 0; i < n; i++) {
        struct kevent add;
        EV_SET(&add, (uintptr_t)nums[i], EVFILT_SIGNAL, EV_ADD, 0, 0, NULL);
        if (kevent(kq, &add, 1, NULL, 0, NULL) != 0) {
            int saved = errno;
            close(kq);
            errno = saved;
            return -1;
        }
    }
    // A signal already pending when the filter was added never fires it, so the
    // queue is read first
    sigset_t pend;
    if (sigpending(&pend) == 0) {
        for (int64_t i = 0; i < n; i++) {
            if (sigismember(&pend, (int)nums[i]) == 1) {
                close(kq);
                cool_sig_consume(&set, (int)nums[i]);
                cool_sig_fill(out5, nums[i], 0, 0, 0, 0);
                return 1;
            }
        }
    }
    struct kevent ev;
    int got;
    for (;;) {
        int64_t left = cool_sig_left_ms(&deadline);
        struct timespec ts = { (time_t)(left / 1000), (long)(left % 1000) * 1000000L };
        got = kevent(kq, NULL, 0, &ev, 1, timeout_ms < 0 ? NULL : &ts);
        if (got >= 0 || errno != EINTR) {
            break;
        }
    }
    int saved = errno;
    close(kq);
    if (got < 0) {
        errno = saved;
        return -1;
    }
    if (got == 0) {
        return 0;
    }
    cool_sig_consume(&set, (int)ev.ident);
    cool_sig_fill(out5, (int64_t)ev.ident, 0, 0, 0, 0);
    return 1;
#else
    (void)out5;
    (void)deadline;
    errno = ENOSYS;
    return -1;
#endif
}

/** Sends the signal numbered number to pid with kill(2)'s pid conventions. 0 on
 *  success, a refusal code for no signal number, COOL_SIG_PID for a pid outside
 *  INT32_MIN + 1 to INT32_MAX, or -1 with errno. kill(2) takes a 32 bit pid_t, so a
 *  wider pid would reach it cut to its low word, another process or a broadcast:
 *  2^32 is the caller's group and 2^32 - 1 every process the caller may signal. The
 *  smallest int32 is refused too, since its negation, the group it names, has no
 *  int32. std.signal sends only to one process and refuses a pid of 0 or below
 *  before it calls this. */
int64_t cool_sig_send(int64_t pid, int64_t number) {
    int64_t r = cool_sig_refusal(number, COOL_SIG_USE_SEND);
    if (r != COOL_SIG_OK) {
        return r;
    }
    if (pid < (int64_t)INT32_MIN + 1 || pid > (int64_t)INT32_MAX) {
        return COOL_SIG_PID;
    }
    if (kill((pid_t)pid, (int)number) != 0) {
        return -1;
    }
    return COOL_SIG_OK;
}

/** Sets the signal numbered number to ignored (ignore 1) or to its default action
 *  (ignore 0) for the whole process. 0 on success, a refusal code, or -1 with
 *  errno. */
int64_t cool_sig_disposition(int64_t number, int64_t ignore) {
#ifdef COOL_LIB_BUILD
    (void)number;
    (void)ignore;
    return COOL_SIG_LIBRARY;
#else
    int64_t r = cool_sig_refusal(number, ignore ? COOL_SIG_USE_IGNORE : COOL_SIG_USE_DEFAULT);
    if (r != COOL_SIG_OK) {
        return r;
    }
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = ignore ? SIG_IGN : SIG_DFL;
    sigemptyset(&sa.sa_mask);
    if (sigaction((int)number, &sa, NULL) != 0) {
        return -1;
    }
    return COOL_SIG_OK;
#endif
}

/** Whether the signal numbered number arrived ignored, the disposition a child the
 *  runtime starts takes for it. SIGCHLD always answers 0, so every child starts with
 *  it at the default. */
int64_t cool_sig_snapshot_ignored(int64_t number) {
    if (!cool_sig_in_range(number) || number >= NSIG || number == SIGCHLD) {
        return 0;
    }
    return cool_sig_snap[number];
}

/** Whether signal_block claimed the signal numbered number and the main thread has
 *  not unblocked it since. */
int64_t cool_sig_is_claimed(int64_t number) {
    if (!cool_sig_in_range(number) || number >= NSIG) {
        return 0;
    }
    pthread_mutex_lock(&cool_sig_mu);
    int64_t on = cool_sig_claimed[number];
    pthread_mutex_unlock(&cool_sig_mu);
    return on;
}
