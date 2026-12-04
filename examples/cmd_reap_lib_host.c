/* A C host for examples/cmd_reap_lib.dusk built with build --lib. It forks a child
   of its own that exits 42, lets it become a zombie, and asks the library to reap
   orphans: a library leaves the host's children to the host, so the answer is 0
   and the host's own wait still reads 42. A child the library started and closed
   without a wait is reaped by that same call, and one it waits for reads its own
   status. */
#include <errno.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include "cmd_reap_lib.h"

/* The state letter /proc gives pid, or '?' when it has none. */
static char proc_state(long pid) {
    char path[64];
    snprintf(path, sizeof path, "/proc/%ld/stat", pid);
    FILE *f = fopen(path, "re");
    if (!f) {
        return '?';
    }
    char line[512];
    char state = '?';
    if (fgets(line, sizeof line, f)) {
        char *close = strrchr(line, ')');
        if (close && close[1] == ' ') {
            state = close[2];
        }
    }
    fclose(f);
    return state;
}

/* Waits up to five seconds for pid to become a zombie. */
static int await_zombie(long pid) {
    struct timespec tick = { 0, 10000000 };
    for (int i = 0; i < 500; i++) {
        if (proc_state(pid) == 'Z') {
            return 1;
        }
        nanosleep(&tick, NULL);
    }
    return 0;
}

int main(void) {
    signal(SIGCHLD, SIG_DFL);
    pid_t own = fork();
    if (own == 0) {
        _exit(42);
    }
    long forgotten = (long)reap_lib_forget();
    if (!await_zombie((long)own) || forgotten <= 0 || !await_zombie(forgotten)) {
        printf("host: the children did not exit\n");
        return 1;
    }
    printf("host: the library's reap_orphans answered %lld\n", (long long)reap_lib_orphans());
    printf("host: the library's closed child %s\n", proc_state(forgotten) == '?' ? "is reaped" : "is left");
    int st = 0;
    pid_t got = waitpid(own, &st, 0);
    if (got == own && WIFEXITED(st)) {
        printf("host: its own child exited %d\n", WEXITSTATUS(st));
    } else {
        printf("host: its own wait answered %s\n", strerror(errno));
    }
    printf("host: the library's waited child exited %lld\n", (long long)reap_lib_run());
    printf("host: the library's reap_orphans answered %lld\n", (long long)reap_lib_orphans());
    return 0;
}
