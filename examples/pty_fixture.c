#define _GNU_SOURCE
#include <fcntl.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

/* A pseudo terminal for the std.term records, so no record touches the terminal it
   was started from. The master and every slave open carry O_NOCTTY, so opening one
   never makes it a controlling terminal; a record that wants that calls
   term_take_control itself. */

/* Opens a new pty master sized 24 rows by 80 columns, its slave unlocked, and
   writes the slave's path, NUL terminated, into name. The master fd, or -1. */
int64_t pty_fixture_open(char *name, int64_t cap) {
    int master = posix_openpt(O_RDWR | O_NOCTTY | O_CLOEXEC);
    if (master < 0) {
        return -1;
    }
    struct winsize ws;
    memset(&ws, 0, sizeof ws);
    ws.ws_row = 24;
    ws.ws_col = 80;
    if (grantpt(master) != 0 || unlockpt(master) != 0 || ioctl(master, TIOCSWINSZ, &ws) != 0 ||
        cap <= 0 || ptsname_r(master, name, (size_t)cap) != 0) {
        close(master);
        return -1;
    }
    return master;
}

/* Opens the slave at path, read and write, never as a controlling terminal. The fd,
   or -1. */
int64_t pty_fixture_slave(const char *path) {
    return open(path, O_RDWR | O_NOCTTY | O_CLOEXEC);
}

/* Closes fd. */
void pty_fixture_close(int64_t fd) {
    close((int)fd);
}

/* Ends this process at once with code, past every exit handler, the way a process
   killed by a signal never runs them. */
void pty_fixture_quit(int64_t code) {
    _exit((int)code);
}

/* This process's pid and process group. */
int64_t pty_fixture_pid(void) {
    return (int64_t)getpid();
}

int64_t pty_fixture_pgrp(void) {
    return (int64_t)getpgrp();
}
