/* A C host for examples/signal_lib.dusk built with build --lib. It starts itself
   again with SIGCHLD ignored, the way a shell's trap '' CHLD leaves it, so the
   runtime the library carries meets a disposition an executable's runtime would
   reset before main. It then asks the library to block SIGTERM and to ignore
   SIGHUP, and reads all three back after. Everything else it reads starts from a
   known state: an ignored signal and the mask both survive exec, so whatever
   started the host, a runner that ignores SIGPIPE among them, is set aside first. */
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "signal_lib.h"

/* How the process treats sig: ignored, at its default, or caught. */
static const char *disposition(int sig) {
    struct sigaction sa;
    if (sigaction(sig, NULL, &sa) != 0) {
        return "unknown";
    }
    if (!(sa.sa_flags & SA_SIGINFO) && sa.sa_handler == SIG_IGN) {
        return "ignored";
    }
    if (!(sa.sa_flags & SA_SIGINFO) && sa.sa_handler == SIG_DFL) {
        return "at its default";
    }
    return "caught";
}

int main(int argc, char **argv) {
    if (argc < 2 || strcmp(argv[1], "again") != 0) {
        sigset_t none;
        sigemptyset(&none);
        pthread_sigmask(SIG_SETMASK, &none, NULL);
        signal(SIGHUP, SIG_DFL);
        signal(SIGPIPE, SIG_DFL);
        signal(SIGCHLD, SIG_IGN);
        execl("/proc/self/exe", argv[0], "again", (char *)NULL);
        perror("signal_lib_host: exec");
        return 1;
    }
    printf("host: SIGCHLD %s before the library is called\n", disposition(SIGCHLD));
    fflush(stdout);
    long long blocked = (long long)signal_lib_block();
    long long ignored = (long long)signal_lib_ignore_hup();
    fflush(stdout);
    sigset_t cur;
    pthread_sigmask(SIG_BLOCK, NULL, &cur);
    printf("host: the library answered %lld and %lld\n", blocked, ignored);
    printf("host: SIGTERM %s in the host's mask\n", sigismember(&cur, SIGTERM) ? "blocked" : "not blocked");
    printf("host: SIGHUP %s, SIGCHLD %s, SIGPIPE %s\n", disposition(SIGHUP), disposition(SIGCHLD), disposition(SIGPIPE));
    return 0;
}
