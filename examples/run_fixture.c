/* The C side of run_fd_kept.dusk and run_concurrent.dusk: clears a descriptor's
   close on exec flag, so a shell run starts with it open, the way a program hands a
   shell a descriptor on purpose, and reads a signal's disposition. */

#include <fcntl.h>
#include <signal.h>
#include <stddef.h>
#include <stdint.h>

/* 0, or -1 when fcntl fails. */
int64_t run_fd_inherit(int64_t fd) {
    int flags = fcntl((int)fd, F_GETFD);
    if (flags < 0) {
        return -1;
    }
    return fcntl((int)fd, F_SETFD, flags & ~FD_CLOEXEC) < 0 ? -1 : 0;
}

/* 1 when the signal numbered number is ignored, 0 at its default, 2 caught, -1 when
   sigaction fails. */
int64_t run_disposition(int64_t number) {
    struct sigaction sa;
    if (sigaction((int)number, NULL, &sa) != 0) {
        return -1;
    }
    if (sa.sa_flags & SA_SIGINFO) {
        return 2;
    }
    return sa.sa_handler == SIG_IGN ? 1 : sa.sa_handler == SIG_DFL ? 0 : 2;
}
