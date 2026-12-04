/* A C host for examples/term_lib.dusk built with build --lib. It opens a pseudo
   terminal of its own, never the terminal it was started from, asks the library to
   change it every way std.term can, and reads it back after: the library is refused
   each time, so the terminal still echoes and the host's session is its own. */
#define _GNU_SOURCE
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>
#include "term_lib.h"

int main(void) {
    int master = posix_openpt(O_RDWR | O_NOCTTY | O_CLOEXEC);
    char name[256];
    if (master < 0 || grantpt(master) != 0 || unlockpt(master) != 0 ||
        ptsname_r(master, name, sizeof name) != 0) {
        puts("host: no pseudo terminal");
        return 1;
    }
    struct winsize ws;
    memset(&ws, 0, sizeof ws);
    ws.ws_row = 24;
    ws.ws_col = 80;
    ioctl(master, TIOCSWINSZ, &ws);
    int fd = open(name, O_RDWR | O_NOCTTY | O_CLOEXEC);
    if (fd < 0) {
        puts("host: the slave did not open");
        return 1;
    }
    pid_t sid = getsid(0);
    long long refused = (long long)term_lib_change(fd);
    fflush(stdout);
    printf("host: the library was refused %lld times\n", refused);
    long long read = (long long)term_lib_read(fd);
    fflush(stdout);
    printf("host: the library's reads answered %lld\n", read);
    struct termios t;
    if (tcgetattr(fd, &t) == 0 && (t.c_lflag & ECHO) != 0 && (t.c_lflag & ICANON) != 0) {
        puts("host: the terminal still echoes, in canonical mode");
    } else {
        puts("host: the terminal changed");
    }
    puts(getsid(0) == sid ? "host: the session is unchanged" : "host: the session moved");
    close(fd);
    close(master);
    return 0;
}
