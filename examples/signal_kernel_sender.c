/* signal_kernel_sender.c: raises SIGIO the way the kernel does for a descriptor
   armed with F_SETSIG, for examples/signal_kernel_sender.dusk. The siginfo such a
   signal carries holds the band and the descriptor where a kill(2) holds the
   sender's pid and uid. */
#define _GNU_SOURCE
#include <fcntl.h>
#include <signal.h>
#include <stdint.h>
#include <unistd.h>

/* Opens a pipe whose read end raises SIGIO at this process when data arrives, and
   writes one byte into it. 0 once the byte is written, -1 when a call failed. The
   pipe stays open, so the signal's descriptor names an open file. */
int64_t sigio_raise(void) {
    int ends[2];
    if (pipe(ends) != 0) {
        return -1;
    }
    if (fcntl(ends[0], F_SETOWN, getpid()) != 0 || fcntl(ends[0], F_SETSIG, SIGIO) != 0) {
        return -1;
    }
    int flags = fcntl(ends[0], F_GETFL);
    if (flags < 0 || fcntl(ends[0], F_SETFL, flags | O_ASYNC | O_NONBLOCK) != 0) {
        return -1;
    }
    return write(ends[1], "x", 1) == 1 ? 0 : -1;
}
