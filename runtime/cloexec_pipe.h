/* cloexec_pipe.h: the pipe the runtime opens for itself, close on exec and with both
   ends at 3 or above. The spawn core carries a child's streams and its error report
   over it, and the heap report's signal handler wakes the report thread through it.

   Both functions are static, so each unit that includes this has its own copy and no
   name leaves it: a program's C source may define a function of either name.

   Not a standalone source. process.c and heap_report.h include it. */
#ifndef COOL_CLOEXEC_PIPE_H
#define COOL_CLOEXEC_PIPE_H

#include <errno.h>
#include <fcntl.h>
#include <unistd.h>

#if !defined(__APPLE__)
/* glibc and musl declare it only under _GNU_SOURCE, which runtime.c leaves unset */
extern int pipe2(int fds[2], int flags);
#endif

/* Closes whichever ends of p are open and marks both closed, keeping errno, so the
   caller reads the reason the pipe could not be made. Always -1. */
static inline int cool_proc_pipe_drop(int p[2]) {
    int saved = errno;
    for (int i = 0; i < 2; i++) {
        if (p[i] >= 0) {
            close(p[i]);
        }
        p[i] = -1;
    }
    errno = saved;
    return -1;
}

/* Moves a descriptor that landed on 0, 1, or 2 to the first number above them,
   close on exec, so a program started with a standard stream closed never has a
   pipe or the error pipe on that number, where the child's dup2 onto it would
   clobber it. -1 with errno when the move fails, the original closed either way. */
static inline int cool_proc_lift(int fd) {
    if (fd < 0 || fd > 2) {
        return fd;
    }
    int moved = fcntl(fd, F_DUPFD_CLOEXEC, 3);
    int saved = errno;
    close(fd);
    errno = saved;
    return moved;
}

/* A close on exec pipe with both ends at 3 or above. 0, or -1 with errno, no end left
   open. */
static inline int cool_proc_pipe(int p[2]) {
#if defined(__APPLE__)
    /* macOS has no pipe2; the gap before FD_CLOEXEC is written untested. An end whose
       flag could not be set would reach every child, so the pipe is given up. */
    if (pipe(p) != 0) {
        return -1;
    }
    if (fcntl(p[0], F_SETFD, FD_CLOEXEC) != 0 || fcntl(p[1], F_SETFD, FD_CLOEXEC) != 0) {
        return cool_proc_pipe_drop(p);
    }
#else
    if (pipe2(p, O_CLOEXEC) != 0) {
        return -1;
    }
#endif
    p[0] = cool_proc_lift(p[0]);
    p[1] = cool_proc_lift(p[1]);
    return p[0] < 0 || p[1] < 0 ? cool_proc_pipe_drop(p) : 0;
}

#endif
