#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

/* An exit handler registered by a constructor that runs before the runtime's at
   priority 102, so the handler runs after the runtime's exit guard has committed the
   exit. From it a fault comes on another thread, or on the exiting thread itself. */
void cool_std_fault(int64_t cls, const char *text, int64_t n);

static int fault_exit_mode = 0;

static void *fault_exit_late(void *arg) {
    (void)arg;
    cool_std_fault(13, "a fault after the exit", 22);
    return NULL;
}

static void fault_exit_after_guard(void) {
    if (fault_exit_mode == 1) {
        pthread_t t;
        pthread_create(&t, NULL, fault_exit_late, NULL);
        struct timespec wait = {0, 200 * 1000000L};
        nanosleep(&wait, NULL);
        printf("handler: the exit went on\n");
        return;
    }
    if (fault_exit_mode == 2) {
        cool_std_fault(13, "a fault in an exit handler", 26);
    }
}

__attribute__((constructor(101))) static void fault_exit_register(void) {
    atexit(fault_exit_after_guard);
}

/* Picks what the handler does: 1 a fault on another thread, 2 a fault on the
   exiting thread. */
void fault_exit_arm(int64_t mode) {
    fault_exit_mode = (int)mode;
}
