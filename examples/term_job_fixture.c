#define _GNU_SOURCE
#include <fcntl.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

/* A stand in for a login shell, for examples/term_job_restores.dusk. A child of the
   program leads a new session whose controlling terminal is a pseudo terminal it
   opens itself, never the terminal the program was started from, and runs the
   program again as a foreground job in a process group of its own, with the
   terminal as descriptor 3. Signals go only to processes this file forks. */

static void job_fixture_alarm(int s) {
    (void)s;
}

/* The session's side: runs self with the words job and leg as a foreground job,
   waits for it to end or stop, and reads the terminal. Writes the job's exit code,
   or 128 and the signal that ended it, to report, and exits 0 when the terminal is
   back to echo and canonical mode, 1 when it is still raw, 2 when the job stopped,
   3 when it neither ended nor stopped within ten seconds, and 4 on a setup
   failure. */
static void job_fixture_session(const char *self, const char *leg, int report) {
    if (setsid() < 0) {
        _exit(4);
    }
    int master = posix_openpt(O_RDWR | O_NOCTTY);
    char name[256];
    if (master < 0 || grantpt(master) != 0 || unlockpt(master) != 0 || ptsname_r(master, name, sizeof name) != 0) {
        _exit(4);
    }
    int slave = open(name, O_RDWR | O_NOCTTY);
    if (slave < 0 || ioctl(slave, TIOCSCTTY, 0) != 0) {
        _exit(4);
    }
    signal(SIGTTOU, SIG_IGN);
    pid_t job = fork();
    if (job < 0) {
        _exit(4);
    }
    if (job == 0) {
        close(report);
        setpgid(0, 0);
        tcsetpgrp(slave, getpgrp());
        signal(SIGTTOU, SIG_DFL);
        dup2(slave, 3);
        execl(self, self, "job", leg, (char *)NULL);
        _exit(127);
    }
    setpgid(job, job);
    tcsetpgrp(slave, job);
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = job_fixture_alarm;
    sigaction(SIGALRM, &sa, NULL);
    alarm(10);
    int st = 0;
    pid_t r = waitpid(job, &st, WUNTRACED);
    if (r < 0 || WIFSTOPPED(st)) {
        kill(job, SIGKILL);
        waitpid(job, &st, 0);
        _exit(r < 0 ? 3 : 2);
    }
    int code = WIFEXITED(st) ? WEXITSTATUS(st) : 128 + WTERMSIG(st);
    if (write(report, &code, sizeof code) != (ssize_t)sizeof code) {
        _exit(4);
    }
    struct termios t;
    if (tcgetattr(slave, &t) != 0 || (t.c_lflag & ECHO) == 0 || (t.c_lflag & ICANON) == 0) {
        _exit(1);
    }
    _exit(0);
}

/* Runs a session that starts self as a job with leg: the job's exit code times 8
   plus the session's exit code, as job_fixture_session describes them, or -1. */
int64_t job_fixture_run(const char *self, const char *leg) {
    int pipefd[2];
    if (pipe(pipefd) != 0) {
        return -1;
    }
    /* The session's child copies stdout's buffer, and a sanitizer's _exit flushes
       it, so print nothing twice */
    fflush(stdout);
    fflush(stderr);
    pid_t s = fork();
    if (s < 0) {
        close(pipefd[0]);
        close(pipefd[1]);
        return -1;
    }
    if (s == 0) {
        close(pipefd[0]);
        job_fixture_session(self, leg, pipefd[1]);
    }
    close(pipefd[1]);
    int code = 0;
    ssize_t n = read(pipefd[0], &code, sizeof code);
    close(pipefd[0]);
    int st = 0;
    if (waitpid(s, &st, 0) < 0 || !WIFEXITED(st)) {
        return -1;
    }
    if (n != (ssize_t)sizeof code) {
        code = 0;
    }
    return (int64_t)code * 8 + WEXITSTATUS(st);
}

/* Starts a child in a process group of its own, a group of this session to hand
   the terminal's foreground to, which ends when its parent does, or after ten
   seconds. Its pid, or -1. */
int64_t job_fixture_group(void) {
    pid_t parent = getpid();
    fflush(stdout);
    fflush(stderr);
    pid_t p = fork();
    if (p == 0) {
        setpgid(0, 0);
        prctl(PR_SET_PDEATHSIG, SIGKILL);
        if (getppid() != parent) {
            _exit(0);
        }
        alarm(10);
        pause();
        _exit(0);
    }
    if (p > 0) {
        setpgid(p, p);
    }
    return p;
}
