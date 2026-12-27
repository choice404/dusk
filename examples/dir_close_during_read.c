#include <pthread.h>
#include <sched.h>
#include <stddef.h>
#include <string.h>

// Holds the runtime between the read of a directory entry and the copy of its name,
// where it measures the name, for as long as the program likes
static pthread_t reader;
static int isArmed;
static int hasPaused;
static int canGoOn;
static char held[256];

static size_t measure(const char *text) {
    const volatile char *at = text;
    size_t n = 0;
    while (at[n] != 0) {
        n++;
    }
    return n;
}

// The program's strlen comes before the C library's at the link. It waits once, on the
// armed thread's first name that is neither . nor ..
size_t strlen(const char *text) {
    if (__atomic_load_n(&isArmed, __ATOMIC_ACQUIRE) && pthread_equal(pthread_self(), reader) && text[0] != '.') {
        __atomic_store_n(&isArmed, 0, __ATOMIC_RELEASE);
        size_t n = measure(text);
        for (size_t i = 0; i <= n && i < sizeof held; i++) {
            held[i] = text[i];
        }
        __atomic_store_n(&hasPaused, 1, __ATOMIC_RELEASE);
        while (!__atomic_load_n(&canGoOn, __ATOMIC_ACQUIRE)) {
            sched_yield();
        }
    }
    return measure(text);
}

void pause_reads_here(void) {
    reader = pthread_self();
    __atomic_store_n(&isArmed, 1, __ATOMIC_RELEASE);
}

void pause_wait(void) {
    while (!__atomic_load_n(&hasPaused, __ATOMIC_ACQUIRE)) {
        sched_yield();
    }
}

void pause_go_on(void) {
    __atomic_store_n(&canGoOn, 1, __ATOMIC_RELEASE);
}

// The name the reader was held on
char *pause_held(void) {
    return held;
}
