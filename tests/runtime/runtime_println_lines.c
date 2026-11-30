/* The line printers from four threads at once: each line a thread prints must
   reach stdout whole, its text and its newline together, as puts keeps a one
   word string's line. The file is compiled in through the @csource of
   examples/runtime_println_lines.dusk. stdout goes to a scratch file in TMPDIR
   while the threads print, and the file is read back and every line checked to be
   one thread's text, the right number of times. */

#include <fcntl.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

void cool_println_bytes(const char *p, int64_t n);
void cool_println_cstr(const char *s);

#define THREADS 4
#define LINES 20000
#define TEXT_LEN 6

static const char *texts[THREADS] = { "aaaaaa", "bbbbbb", "cccccc", "dddddd" };
static int use_bytes = 1;

static void *printer(void *arg) {
    const char *s = arg;
    for (int i = 0; i < LINES; i++) {
        if (use_bytes) {
            cool_println_bytes(s, TEXT_LEN);
        } else {
            cool_println_cstr(s);
        }
    }
    return NULL;
}

/* Prints LINES lines from each of the threads into path through one printer, and
   answers how many lines of the file are not a whole text, -1 when the run could
   not be set up */
static int64_t torn_lines(const char *path, int bytes, int64_t *total) {
    use_bytes = bytes;
    fflush(stdout);
    int saved = dup(1);
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (saved < 0 || fd < 0) {
        return -1;
    }
    dup2(fd, 1);
    close(fd);
    pthread_t t[THREADS];
    for (int i = 0; i < THREADS; i++) {
        pthread_create(&t[i], NULL, printer, (void *)texts[i]);
    }
    for (int i = 0; i < THREADS; i++) {
        pthread_join(t[i], NULL);
    }
    fflush(stdout);
    dup2(saved, 1);
    close(saved);
    FILE *f = fopen(path, "rb");
    if (!f) {
        return -1;
    }
    int64_t counts[THREADS] = { 0 };
    int64_t torn = 0;
    *total = 0;
    char line[64];
    while (fgets(line, sizeof line, f)) {
        (*total)++;
        int whole = 0;
        for (int i = 0; i < THREADS; i++) {
            if (strlen(line) == TEXT_LEN + 1 && memcmp(line, texts[i], TEXT_LEN) == 0 && line[TEXT_LEN] == '\n') {
                counts[i]++;
                whole = 1;
            }
        }
        torn += whole ? 0 : 1;
    }
    fclose(f);
    for (int i = 0; i < THREADS; i++) {
        torn += counts[i] == LINES ? 0 : 1;
    }
    return torn;
}

/* Runs both printers and answers how many lines came out torn */
int64_t rt_println_lines(void) {
    const char *t = getenv("TMPDIR");
    if (!t || !*t) {
        t = "/tmp";
    }
    char path[512];
    snprintf(path, sizeof path, "%s/dusk_rtl_%d", t, (int)getpid());
    int64_t bad = 0;
    static const char *names[2] = { "println_cstr", "println_bytes" };
    for (int bytes = 0; bytes <= 1; bytes++) {
        int64_t total = 0;
        int64_t torn = torn_lines(path, bytes, &total);
        unlink(path);
        if (torn < 0) {
            printf("%s: could not redirect stdout\n", names[bytes]);
            return 1;
        }
        printf("%s: %d threads, %lld lines, %lld torn\n", names[bytes], THREADS, (long long)total, (long long)torn);
        bad += torn;
    }
    fflush(stdout);
    return bad;
}
