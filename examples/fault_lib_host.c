/* A C host for examples/fault_lib.dusk built with build --lib. It starts itself
   again three times, each child with DUSK_FAULT=core in its environment and its
   stderr on a pipe, and reports how each ended and what it wrote there: one that
   calls nothing in the library, one that raises a fault through it, and one that
   tries to claim the fault hook. A library's runtime has no constructor, so the
   first writes nothing; its faults abort, so the second ends by SIGABRT with the
   host's atexit handler skipped as abort skips it; and the third is refused. */
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>
#include "fault_lib.h"

static void host_atexit(void) {
    fputs("the host's atexit handler ran\n", stderr);
}

/* The child's side: what names the library call to make. */
static int child(const char *what) {
    struct rlimit none = {0, 0};
    setrlimit(RLIMIT_CORE, &none);
    signal(SIGABRT, SIG_DFL);
    atexit(host_atexit);
    if (strcmp(what, "raise") == 0) {
        fault_lib_raise();
        fputs("the host continued\n", stderr);
        return 0;
    }
    if (strcmp(what, "claim") == 0) {
        long long token = (long long)fault_lib_claim();
        fprintf(stderr, "the claim answered %s\n", token > 0 ? "a token" : "0");
        return 0;
    }
    return 0;
}

/* Starts this host again as a child doing what, then prints how it ended and each
   line it wrote to stderr. */
static void run_child(const char *what) {
    int p[2];
    if (pipe(p) != 0) {
        perror("fault_lib_host: pipe");
        exit(1);
    }
    fflush(stdout);
    pid_t pid = fork();
    if (pid == 0) {
        dup2(p[1], 2);
        close(p[0]);
        close(p[1]);
        setenv("DUSK_FAULT", "core", 1);
        execl("/proc/self/exe", "fault_lib_host", "child", what, (char *)NULL);
        _exit(127);
    }
    close(p[1]);
    char buf[4096];
    size_t n = 0;
    ssize_t r;
    while (n < sizeof buf - 1 && (r = read(p[0], buf + n, sizeof buf - 1 - n)) > 0) {
        n += (size_t)r;
    }
    buf[n] = 0;
    close(p[0]);
    int st = 0;
    waitpid(pid, &st, 0);
    if (WIFSIGNALED(st)) {
        printf("%s: ended by %s\n", what, WTERMSIG(st) == SIGABRT ? "SIGABRT" : "another signal");
    } else {
        printf("%s: exited with %d\n", what, WEXITSTATUS(st));
    }
    if (n == 0) {
        printf("%s: nothing on stderr\n", what);
    }
    for (char *line = strtok(buf, "\n"); line; line = strtok(NULL, "\n")) {
        printf("%s: stderr: %s\n", what, line);
    }
}

int main(int argc, char **argv) {
    if (argc > 2 && strcmp(argv[1], "child") == 0) {
        return child(argv[2]);
    }
    run_child("quiet");
    run_child("raise");
    run_child("claim");
    return 0;
}
