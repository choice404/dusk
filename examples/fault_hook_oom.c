#define _GNU_SOURCE
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/resource.h>
#include <unistd.h>

/* Every block taken while exhausting memory, newest first, chained through its
   first word with its size in the second, so nothing is lost and the program can let
   a few small ones go. */
static void **fixture_kept = NULL;

/* The address space the process maps now, in bytes, or 0 when it cannot be read. */
static int64_t fixture_mapped(void) {
    FILE *f = fopen("/proc/self/statm", "re");
    if (!f) {
        return 0;
    }
    long pages = 0;
    int n = fscanf(f, "%ld", &pages);
    fclose(f);
    return n == 1 ? (int64_t)pages * (int64_t)sysconf(_SC_PAGESIZE) : 0;
}

/* Caps the address space a little above what the process maps now and allocates
   until malloc refuses every size down to 64 bytes, then gives up to 64 of the last
   blocks of at most 256 bytes back, so a short string can still be made while a
   large block still cannot. Answers the blocks taken, or -1 when the cap cannot be
   set. */
int64_t fixture_exhaust(void) {
    int64_t mapped = fixture_mapped();
    struct rlimit rl;
    if (mapped <= 0 || getrlimit(RLIMIT_AS, &rl) != 0) {
        return -1;
    }
    rl.rlim_cur = (rlim_t)(mapped + 48 * 1024 * 1024);
    if (setrlimit(RLIMIT_AS, &rl) != 0) {
        return -1;
    }
    int64_t taken = 0;
    for (size_t size = 1024 * 1024; size >= 64; size /= 2) {
        void **p;
        while ((p = malloc(size)) != NULL) {
            p[0] = fixture_kept;
            p[1] = (void *)size;
            fixture_kept = p;
            taken++;
        }
    }
    for (int i = 0; i < 64 && fixture_kept && (size_t)fixture_kept[1] <= 256; i++) {
        void **next = fixture_kept[0];
        free(fixture_kept);
        fixture_kept = next;
    }
    return taken;
}

/* Whether malloc can hand out size bytes now; the block goes straight back. */
int64_t fixture_can_alloc(int64_t size) {
    void *p = malloc((size_t)size);
    free(p);
    return p != NULL;
}
