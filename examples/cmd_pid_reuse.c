/* The C side of cmd_pid_reuse.dusk: a wait that takes any child behind std.command's
   back, a poll that waits for a descriptor to turn readable, and the write that sets
   the last pid a PID namespace handed out, so the next fork in it gets a chosen pid. */

#include <fcntl.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

int64_t pid_reuse_wait_any(void) {
    int status = 0;
    return (int64_t)waitpid(-1, &status, 0);
}

int64_t pid_reuse_wait_readable(int64_t fd) {
    struct pollfd p = { .fd = (int)fd, .events = POLLIN, .revents = 0 };
    return (int64_t)poll(&p, 1, 10000);
}

int64_t pid_reuse_set_last(int64_t pid) {
    char text[32];
    int n = snprintf(text, sizeof text, "%lld", (long long)pid);
    int fd = open("/proc/sys/kernel/ns_last_pid", O_WRONLY | O_CLOEXEC);
    if (fd < 0) {
        return -1;
    }
    ssize_t wrote = write(fd, text, (size_t)n);
    close(fd);
    return wrote == n ? 0 : -1;
}
