#define _GNU_SOURCE
/* Faults the runtime raises with one of its own tables or locks in hand, each
   reached on purpose with the fault hook claimed, and a hook that then touches what
   the fault could have left behind. examples/fault_lock_cases.dusk compiles this
   file in and runs the case its first argument names.

   An out of memory fault is reached by failing allocations on the calling thread
   only: this file defines malloc, realloc, and calloc over glibc's own, and fails
   the kinds a case arms. The hook's thread never fails, so the hook can allocate.

   Each case writes its hook's lines to stderr, and a hook that finishes ends the
   process with the fault's class status; one stuck on a lock the parked thread
   kept runs out the limit instead. */

#include <errno.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

extern void *__libc_malloc(size_t n);
extern void *__libc_realloc(void *p, size_t n);
extern void *__libc_calloc(size_t a, size_t b);

#define K_MALLOC 1
#define K_REALLOC 2
#define K_CALLOC 4

// The allocation kinds the calling thread fails, none until a case arms them
static __thread int fail_kinds = 0;

void *malloc(size_t n) {
    if (fail_kinds & K_MALLOC) {
        errno = ENOMEM;
        return NULL;
    }
    return __libc_malloc(n);
}

void *realloc(void *p, size_t n) {
    if (fail_kinds & K_REALLOC) {
        errno = ENOMEM;
        return NULL;
    }
    return __libc_realloc(p, n);
}

void *calloc(size_t a, size_t b) {
    if (fail_kinds & K_CALLOC) {
        errno = ENOMEM;
        return NULL;
    }
    return __libc_calloc(a, b);
}

int64_t cool_fault_claim(int64_t limit_ms);
int64_t cool_fault_wait(int64_t token);
void *cool_gen_alloc(int64_t n);
void cool_gen_free(void *p);
void cool_heap_report(void);
int64_t cool_loop_init(void);
int64_t cool_reactor_start(void);
void cool_reactor_stop(void);
void *cool_fd_ready(int64_t fd, int64_t for_write);
int64_t cool_cmd_new_n(const char *path, int64_t n);
char *cool_cmd_path(int64_t h);
void cool_cmd_free(int64_t h);
void cool_site_push(const char *loc) __attribute__((weak));
void cool_site_pop(void) __attribute__((weak));

static const char *the_case = "";
static int64_t the_token = 0;

static void say(const char *s) {
    ssize_t w = write(2, s, strlen(s));
    (void)w;
}

/* The hook: the heap, then what the case touched, then a command */
static void *waiter(void *arg) {
    (void)arg;
    int64_t cls = cool_fault_wait(the_token);
    char line[64];
    snprintf(line, sizeof line, "hook: class %lld\n", (long long)cls);
    say(line);
    for (int i = 0; i < 300; i++) {
        void *p = cool_gen_alloc(40 + i);
        if (p) {
            memset(p, 1, 40);
            cool_gen_free(p);
        }
    }
    say("hook: heap ok\n");
    if (strcmp(the_case, "reactor_arm") == 0) {
        cool_reactor_stop();
        say("hook: reactor stopped\n");
    }
    if (strcmp(the_case, "sites_reuse") == 0) {
        // The report names any drift between the counters and the blocks
        cool_heap_report();
    }
    int64_t h = cool_cmd_new_n("/bin/true", 9);
    if (h > 0) {
        cool_cmd_free(h);
    }
    say("hook: done\n");
    return NULL;
}

/* A parked block handed out again while the chain table cannot grow. Needs a heap
   sites build; answers 3 in any other */
static int64_t case_sites_reuse(void) {
    if (!cool_site_push) {
        say("not a heap sites build\n");
        return 3;
    }
    cool_site_push("warm:1");
    void *p = cool_gen_alloc(24);
    cool_gen_free(p);
    cool_site_pop();
    static char names[300][16];
    for (int i = 0; i < 300; i++) {
        snprintf(names[i], sizeof names[i], "fill:%d", i);
        cool_site_push(names[i]);
        if (i == 100) {
            fail_kinds = K_REALLOC | K_CALLOC;
        }
        void *q = cool_gen_alloc(24);
        cool_gen_free(q);
        cool_site_pop();
    }
    return 0;
}

/* Runs the case name names: reactor_arm, a refused readiness watch; cmd_path, a
   command's path copied while the heap cannot grow; sites_reuse, a parked block
   reused while the heap sites chain table cannot grow. Answers 0 when no fault
   came, 2 for an unknown case or a refused claim */
int64_t rt_fault_lock_case(const char *name) {
    the_case = name;
    the_token = cool_fault_claim(3000);
    if (the_token <= 0) {
        say("claim refused\n");
        return 2;
    }
    pthread_t t;
    if (pthread_create(&t, NULL, waiter, NULL) != 0) {
        return 2;
    }
    usleep(100000);
    if (strcmp(name, "reactor_arm") == 0) {
        cool_loop_init();
        cool_reactor_start();
        (void)cool_fd_ready(987654, 0);
    } else if (strcmp(name, "cmd_path") == 0) {
        int64_t h = cool_cmd_new_n("/bin/true", 9);
        fail_kinds = K_REALLOC;
        for (int i = 0; i < 100000; i++) {
            (void)cool_cmd_path(h);
        }
    } else if (strcmp(name, "sites_reuse") == 0) {
        int64_t rc = case_sites_reuse();
        if (rc != 0) {
            return rc;
        }
    } else {
        say("no such case\n");
        return 2;
    }
    fail_kinds = 0;
    return 0;
}
