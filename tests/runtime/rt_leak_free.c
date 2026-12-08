/* A free of a block racing a leak of the same block. Each trial forks a child that
   starts one thread to free the block and one to leak it, with a spin of its own
   length in front of each so the two land in every order. Either order ends the
   child with a named fault: a leak then a free is the constant fault, and a free
   then a leak is the stale fault. A child that exits on its own let the free
   retire a block the leak had made static, which is what the heap lock must
   prevent. The parent only forks, waits, and reads each child's stderr, so it never
   runs a thread of its own. */

#include <pthread.h>
#include <sched.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

void *cool_gen_alloc(int64_t size);
void cool_gen_free_at(void *p, const char *loc);
void *cool_gen_leak_at(void *p, const char *loc);

static int rt_go = 0;
static int rt_done = 0;
static void *rt_block;
static int rt_spin_free;
static int rt_spin_leak;

/* Spins n turns, so a thread starts its call a little later than the other */
static void rt_spin(int n) {
    for (volatile int i = 0; i < n; i++) {
    }
}

static void *rt_free_one(void *arg) {
    (void)arg;
    while (!__atomic_load_n(&rt_go, __ATOMIC_ACQUIRE)) {
    }
    rt_spin(rt_spin_free);
    cool_gen_free_at(rt_block, NULL);
    __atomic_add_fetch(&rt_done, 1, __ATOMIC_RELEASE);
    return NULL;
}

static void *rt_leak_one(void *arg) {
    (void)arg;
    while (!__atomic_load_n(&rt_go, __ATOMIC_ACQUIRE)) {
    }
    rt_spin(rt_spin_leak);
    cool_gen_leak_at(rt_block, NULL);
    __atomic_add_fetch(&rt_done, 1, __ATOMIC_RELEASE);
    return NULL;
}

/* One trial in a forked child, which never returns. The threads are detached, so
   the fault one of them raises ends the child with no thread left unjoined, and
   the child waits on their count rather than on a join */
static void rt_trial(int64_t t) {
    rt_spin_free = (int)((t * 7) % 37);
    rt_spin_leak = (int)((t * 13 + t / 37) % 41);
    rt_block = cool_gen_alloc(40);
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    pthread_t a;
    pthread_t b;
    if (pthread_create(&a, &attr, rt_free_one, NULL) != 0 || pthread_create(&b, &attr, rt_leak_one, NULL) != 0) {
        fputs("thread failed\n", stderr);
        _exit(3);
    }
    pthread_attr_destroy(&attr);
    __atomic_store_n(&rt_go, 1, __ATOMIC_RELEASE);
    while (__atomic_load_n(&rt_done, __ATOMIC_ACQUIRE) < 2) {
        sched_yield();
    }
    fputs("survived\n", stderr);
    _exit(0);
}

/* Reads a child's whole stderr into buf, NUL terminated */
static void rt_read_all(int fd, char *buf, size_t cap) {
    size_t got = 0;
    ssize_t r;
    while (got + 1 < cap && (r = read(fd, buf + got, cap - 1 - got)) > 0) {
        got += (size_t)r;
    }
    buf[got] = '\0';
}

/* Runs trials and answers how many ended any way but a named constant or stale
   fault, printing the first such child's stderr; -1 when a fork or pipe failed */
int64_t rt_leak_free_race(int64_t trials) {
    int64_t bad = 0;
    fflush(stdout);
    for (int64_t t = 0; t < trials; t++) {
        int fds[2];
        if (pipe(fds) != 0) {
            return -1;
        }
        pid_t pid = fork();
        if (pid < 0) {
            return -1;
        }
        if (pid == 0) {
            dup2(fds[1], 2);
            close(fds[0]);
            close(fds[1]);
            rt_trial(t);
        }
        close(fds[1]);
        char buf[4096];
        rt_read_all(fds[0], buf, sizeof buf);
        close(fds[0]);
        int status = 0;
        waitpid(pid, &status, 0);
        int isNamed = strstr(buf, "free of a string literal or other constant") != NULL ||
                      strstr(buf, "use of a freed or stale pointer") != NULL;
        if (!isNamed || strstr(buf, "Sanitizer") != NULL || !WIFEXITED(status) || WEXITSTATUS(status) == 0) {
            if (bad == 0) {
                fprintf(stderr, "trial %lld: %s", (long long)t, buf);
            }
            bad++;
        }
    }
    return bad;
}
