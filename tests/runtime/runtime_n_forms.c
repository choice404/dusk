/* The runtime's length carrying string entries and its width tagged future
   entries, each string entry checked against a reference written here in plain C
   and each future writer against each reader at widths 8 and 16. The file is
   compiled in through the @csource of examples/runtime_n_forms.dusk, so it links
   the runtime of whichever build runs that program, plain, --release,
   --heap-sites, or a sanitizer build, and every check runs on that build's heap.
   A view here is a malloc'd copy of exactly its bytes with no NUL after them, so
   under address a read past a view's length is a report, not a silent pass.

   Each family prints one line, "ok" or the count that failed, after one line per
   failed check naming it, so the record's expected output fails loudly and says
   where. The faults family runs each misuse in a forked child and checks that it
   aborts with its named sentence. */

#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

/* An error as the runtime stores it, the layout a width 16 slot holds */
struct cool_err {
    const char *p;
    int64_t n;
};

/* A string as an argv block holds it */
struct cool_str {
    const char *p;
    int64_t n;
};

#define STATIC_TAG ((int64_t)1 << 61)

/* Printing, string building, and the heap */
void cool_print_cstr(const char *s);
void cool_println_cstr(const char *s);
void cool_print_bytes(const char *p, int64_t n);
void cool_println_bytes(const char *p, int64_t n);
void cool_eprint_bytes(const char *p, int64_t n);
void *cool_fsb_new(void);
void cool_fsb_bytes(void *h, const char *p, int64_t n);
void cool_fsb_cstr(void *h, const char *s);
int64_t cool_fsb_len(void *h);
char *cool_fsb_fin(void *h);
void cool_gen_free_at(void *p, const char *loc);
int64_t cool_heap_live_blocks(void);

/* The length carrying forms */
int64_t cool_str_eq_n(const char *a, int64_t la, const char *b, int64_t lb);
char *cool_str_concat_n(const char *a, int64_t la, const char *b, int64_t lb);
int64_t cool_hash_bytes(const char *p, int64_t n);
char *cool_read_file_n(const char *path, int64_t n, int64_t *status_len);
int64_t cool_write_file_n(const char *path, int64_t pn, const char *data, int64_t dn);
double cool_parse_float_n(const char *s, int64_t n, int64_t *ok);
char *cool_read_line_n(int64_t *len);
char *cool_read_all_n(int64_t *len);
int64_t cool_strlen0(const char *p);
void *cool_argv_strings(int32_t argc, char **argv);
char *cool_str_copy(const char *p, int64_t n);
void cool_cptr_check(const char *p, int64_t n, const char *loc);
void cool_cbuf_check(const char *p, int64_t n, const char *loc);

/* Futures with an explicit error width and the C completion entry */
int64_t cool_loop_init(void);
void cool_loop_free(void);
void *cool_future_new(int64_t elem_size);
int64_t cool_future_gen(void *f);
void cool_future_release(void *f, int64_t gen);
int64_t cool_future_complete_w(void *f, int64_t gen, void *elem, void *err_stage, int64_t width);
int64_t cool_future_complete_c(void *f, int64_t gen, void *elem, const char *msg);
void cool_future_take_w(void *f, int64_t gen, void *out, void *err_out, int64_t width);
int64_t cool_future_try_w(void *f, int64_t gen, void *out, void *err_out, int64_t width);
void cool_future_wait_w(void *f, int64_t gen, void *out, void *err_out, int64_t width);
int64_t cool_future_await_ms_w(void *f, int64_t gen, int64_t ms, void *out, void *err_out, int64_t width);

static const char *LOC = "tests/runtime/runtime_n_forms.c";

static int64_t fails = 0;

static void check(int ok, const char *what) {
    if (!ok) {
        printf("  failed: %s\n", what);
        fails++;
    }
}

/* The references take C strings and return buffers owned by libc */
static int reference_equal(const char *left, const char *right) {
    return strcmp(left ? left : "", right ? right : "") == 0;
}

static char *reference_concat(const char *left, const char *right) {
    left = left ? left : "";
    right = right ? right : "";
    char *result = malloc(strlen(left) + strlen(right) + 1);
    if (!result) {
        abort();
    }
    strcpy(result, left);
    return strcat(result, right);
}

static int64_t reference_hash(const char *text) {
    const unsigned char *bytes = (const unsigned char *)(text ? text : "");
    uint64_t hash = 0;
    while (*bytes) {
        hash = hash * 31 + *bytes++;
    }
    return (int64_t)hash;
}

/* The stdin fixtures are regular files too */
static char *reference_read_all(FILE *input) {
    if (fseek(input, 0, SEEK_END) != 0) {
        return NULL;
    }
    long size = ftell(input);
    if (size < 0 || fseek(input, 0, SEEK_SET) != 0) {
        return NULL;
    }
    char *text = malloc((size_t)size + 1);
    if (!text) {
        return NULL;
    }
    if (fread(text, 1, (size_t)size, input) != (size_t)size) {
        free(text);
        return NULL;
    }
    text[size] = 0;
    return text;
}

static char *reference_read_file(const char *path) {
    FILE *input = fopen(path ? path : "", "rb");
    if (!input) {
        return NULL;
    }
    char *text = reference_read_all(input);
    if (fclose(input) != 0) {
        free(text);
        return NULL;
    }
    return text;
}

static int64_t reference_write_file(const char *path, const char *data) {
    FILE *output = fopen(path ? path : "", "wb");
    if (!output) {
        return -1;
    }
    data = data ? data : "";
    size_t length = strlen(data);
    size_t written = fwrite(data, 1, length, output);
    if (fclose(output) != 0 || written != length) {
        return -1;
    }
    return (int64_t)written;
}

static char *reference_read_line(void) {
    char *line = NULL;
    size_t capacity = 0;
    ssize_t length = getline(&line, &capacity, stdin);
    if (length < 0) {
        check(feof(stdin), "getline reached the end of input");
        free(line);
        return NULL;
    }
    if (length && line[length - 1] == '\n') {
        line[length - 1] = 0;
    }
    return line;
}

static double reference_parse_float(const char *text, int64_t *ok) {
    *ok = 0;
    if (!text || !*text) {
        return 0.0;
    }
    char *end;
    double value = strtod(text, &end);
    if (*end) {
        return 0.0;
    }
    *ok = 1;
    return value;
}

/* Ends a family: its line, and the failures it counted */
static int64_t family_end(const char *name) {
    int64_t n = fails;
    if (n == 0) {
        printf("%s: ok\n", name);
    } else {
        printf("%s: %lld failed\n", name, (long long)n);
    }
    fails = 0;
    return n;
}

/* A view of n bytes with nothing after them: an exact malloc, never terminated */
static char *view_of(const char *s, size_t n) {
    char *v = malloc(n ? n : 1);
    if (!v) {
        abort();
    }
    memcpy(v, s, n);
    return v;
}

/* The scratch directory every file check writes under, made in TMPDIR */
static char tdir[256];

static void tpath(char *out, size_t cap, const char *name) {
    snprintf(out, cap, "%s/%s", tdir, name);
}

/* Every name the checks create in the scratch directory, and their full paths,
   built before any check runs so the abort handler only unlinks */
static const char *scratch_names[] = { "cap", "in1", "in2", "in3", "in4", "in5", "in6", "in7",
                                       "f1", "empty", "nul", "lp", "lpx" };
#define SCRATCH_N ((int)(sizeof scratch_names / sizeof scratch_names[0]))
static char scratch_paths[SCRATCH_N][512];

static void scratch_clean(void) {
    for (int i = 0; i < SCRATCH_N; i++) {
        unlink(scratch_paths[i]);
    }
    rmdir(tdir);
}

/* A fault that ends the run midway still removes the scratch directory */
static struct sigaction abort_saved;

static void on_abort(int sig) {
    scratch_clean();
    sigaction(SIGABRT, &abort_saved, NULL);
    raise(sig);
}

static int scratch_open(void) {
    const char *t = getenv("TMPDIR");
    if (!t || !*t) {
        t = "/tmp";
    }
    snprintf(tdir, sizeof tdir, "%s/dusk_rtn_XXXXXX", t);
    if (!mkdtemp(tdir)) {
        return 0;
    }
    for (int i = 0; i < SCRATCH_N; i++) {
        tpath(scratch_paths[i], sizeof scratch_paths[i], scratch_names[i]);
    }
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_abort;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGABRT, &sa, &abort_saved);
    return 1;
}

static void scratch_close(void) {
    sigaction(SIGABRT, &abort_saved, NULL);
    scratch_clean();
}

/* Captures what a call writes to stdout, through the descriptor, so the bytes
   compare exactly whatever the stream buffers */
static int cap_saved = -1;

static void cap_begin(void) {
    char path[512];
    tpath(path, sizeof path, "cap");
    fflush(stdout);
    cap_saved = dup(1);
    int fd = open(path, O_RDWR | O_CREAT | O_TRUNC, 0600);
    dup2(fd, 1);
    close(fd);
}

static size_t cap_end(char *buf, size_t cap) {
    char path[512];
    tpath(path, sizeof path, "cap");
    fflush(stdout);
    dup2(cap_saved, 1);
    close(cap_saved);
    FILE *f = fopen(path, "rb");
    if (!f) {
        return 0;
    }
    size_t n = fread(buf, 1, cap, f);
    fclose(f);
    return n;
}

static const char *nul_free[] = {
    "", "a", "ab", "abc", "hello, world", "\xc3\xa9t\xc3\xa9", "a much longer string than the rest, past one line",
    "tab\there", "line\nbreak", "\x01\x7f\xff",
};
#define NUL_FREE_N ((int)(sizeof nul_free / sizeof nul_free[0]))

/* Printing: println_bytes against println_cstr byte for byte */
static int64_t print_family(void) {
    char a[256];
    char b[256];
    for (int i = 0; i < NUL_FREE_N; i++) {
        const char *s = nul_free[i];
        cap_begin();
        cool_println_cstr(s);
        size_t na = cap_end(a, sizeof a);
        cap_begin();
        cool_println_bytes(s, (int64_t)strlen(s));
        size_t nb = cap_end(b, sizeof b);
        check(na == nb && memcmp(a, b, na) == 0, "println_bytes against println_cstr");
        cap_begin();
        cool_print_cstr(s);
        na = cap_end(a, sizeof a);
        cap_begin();
        cool_print_bytes(s, (int64_t)strlen(s));
        nb = cap_end(b, sizeof b);
        check(na == nb && memcmp(a, b, na) == 0, "print_bytes against print_cstr");
    }
    cap_begin();
    cool_println_cstr(NULL);
    size_t na = cap_end(a, sizeof a);
    cap_begin();
    cool_println_bytes(NULL, 0);
    size_t nb = cap_end(b, sizeof b);
    check(na == 1 && nb == 1 && a[0] == '\n' && b[0] == '\n', "println_bytes of the zero string");
    cap_begin();
    cool_println_bytes("a\0b", 3);
    nb = cap_end(b, sizeof b);
    check(nb == 4 && memcmp(b, "a\0b\n", 4) == 0, "println_bytes prints a NUL");
    char *v = view_of("xyzw", 3);
    cap_begin();
    cool_println_bytes(v, 3);
    nb = cap_end(b, sizeof b);
    check(nb == 4 && memcmp(b, "xyz\n", 4) == 0, "println_bytes of a view");
    free(v);
    return family_end("print");
}

/* Equality: lengths first, then bytes, and the zero string equals "" */
static int64_t eq_family(void) {
    for (int i = 0; i < NUL_FREE_N; i++) {
        for (int j = 0; j < NUL_FREE_N; j++) {
            const char *x = nul_free[i];
            const char *y = nul_free[j];
            int64_t want = reference_equal(x, y);
            check(cool_str_eq_n(x, (int64_t)strlen(x), y, (int64_t)strlen(y)) == want, "str_eq_n against strcmp");
            char *vx = view_of(x, strlen(x));
            char *vy = view_of(y, strlen(y));
            check(cool_str_eq_n(vx, (int64_t)strlen(x), vy, (int64_t)strlen(y)) == want, "str_eq_n over views");
            free(vx);
            free(vy);
        }
    }
    check(cool_str_eq_n(NULL, 0, "", 0) == reference_equal(NULL, ""), "the zero string against the empty one");
    check(cool_str_eq_n(NULL, 0, NULL, 0) == 1, "two zero strings");
    check(cool_str_eq_n(NULL, 0, "a", 1) == reference_equal(NULL, "a"), "the zero string against a byte");
    check(cool_str_eq_n("a", 1, NULL, 0) == 0, "a byte against the zero string");
    char *p = view_of("a\0b", 3);
    char *q = view_of("a\0c", 3);
    char *r = view_of("a\0b", 3);
    check(cool_str_eq_n(p, 3, q, 3) == 0, "a NUL then a differing byte");
    check(cool_str_eq_n(p, 3, r, 3) == 1, "equal NUL bearing strings");
    check(cool_str_eq_n(p, 1, q, 1) == 1, "equal prefixes before the NUL");
    free(p);
    free(q);
    free(r);
    const char *s = "abc";
    check(cool_str_eq_n(s, 2, s, 3) == 0, "one address, two lengths");
    check(cool_str_eq_n(s, 3, s, 3) == 1, "one address, one length");
    check(cool_str_eq_n("ab", 2, "abc", 3) == 0, "a prefix is not equal");
    return family_end("eq");
}

/* Concatenation: the bytes of +, a NUL after them, and a real block for two zero
   strings */
static int64_t concat_family(void) {
    for (int i = 0; i < NUL_FREE_N; i++) {
        for (int j = 0; j < NUL_FREE_N; j++) {
            const char *x = nul_free[i];
            const char *y = nul_free[j];
            size_t lx = strlen(x);
            size_t ly = strlen(y);
            char *want = reference_concat(x, y);
            char *vx = view_of(x, lx);
            char *vy = view_of(y, ly);
            char *got = cool_str_concat_n(vx, (int64_t)lx, vy, (int64_t)ly);
            check(got != NULL && memcmp(got, want, lx + ly + 1) == 0, "str_concat_n against strcat");
            free(vx);
            free(vy);
            free(want);
            cool_gen_free_at(got, LOC);
        }
    }
    int64_t before = cool_heap_live_blocks();
    char *z = cool_str_concat_n(NULL, 0, NULL, 0);
    check(z != NULL && z[0] == 0, "two zero strings make a block holding a NUL");
    check(cool_heap_live_blocks() == before + 1, "the zero length result is a live block");
    cool_gen_free_at(z, LOC);
    check(cool_heap_live_blocks() == before, "the zero length result frees");
    z = cool_str_concat_n("ab", 2, NULL, 0);
    check(z != NULL && memcmp(z, "ab", 3) == 0, "a string and the zero string");
    cool_gen_free_at(z, LOC);
    z = cool_str_concat_n(NULL, 0, "cd", 2);
    check(z != NULL && memcmp(z, "cd", 3) == 0, "the zero string and a string");
    cool_gen_free_at(z, LOC);
    char *p = view_of("a\0", 2);
    char *q = view_of("\0b", 2);
    z = cool_str_concat_n(p, 2, q, 2);
    check(z != NULL && memcmp(z, "a\0\0b", 5) == 0, "NUL bearing halves keep every byte");
    cool_gen_free_at(z, LOC);
    free(p);
    free(q);
    return family_end("concat");
}

/* A deterministic generator, so the random strings are the same every run */
static uint64_t rng_state = 0x9E3779B97F4A7C15ull;

static uint64_t rng_next(void) {
    uint64_t x = rng_state;
    x ^= x >> 12;
    x ^= x << 25;
    x ^= x >> 27;
    rng_state = x;
    return x * 0x2545F4914F6CDD1Dull;
}

/* Compare the byte hash with a reference that stops at the first NUL */
static int64_t hash_family(void) {
    char buf[80];
    int64_t agreed = 0;
    for (int i = 0; i < 10000; i++) {
        size_t n = (size_t)(rng_next() % 72);
        for (size_t k = 0; k < n; k++) {
            buf[k] = (char)(1 + rng_next() % 255);
        }
        buf[n] = 0;
        char *v = view_of(buf, n);
        if (cool_hash_bytes(v, (int64_t)n) == reference_hash(buf)) {
            agreed++;
        }
        free(v);
    }
    check(agreed == 10000, "hash_bytes against the reference over random strings");
    check(cool_hash_bytes(NULL, 0) == reference_hash(""), "the zero string hashes as the empty one");
    check(cool_hash_bytes("abc", 0) == 0, "a zero length hashes as the empty string");
    check(cool_hash_bytes("a\0b", 3) == 93315, "a NUL inside is a byte the hash reads");
    check(cool_hash_bytes("ab\0", 3) == 96255, "a trailing NUL is a byte the hash reads");
    check(cool_hash_bytes("\0ab", 3) == 3105, "a leading NUL hashes as the zero it is");
    printf("hash: %lld random strings agree\n", (long long)agreed);
    return family_end("hash");
}

/* The f-string builder's length beside its finished string */
static int64_t fsb_family(void) {
    void *h = cool_fsb_new();
    check(cool_fsb_len(h) == 0, "a fresh builder is empty");
    cool_fsb_bytes(h, "abc", 3);
    check(cool_fsb_len(h) == 3, "bytes append their count");
    cool_fsb_cstr(h, "de");
    check(cool_fsb_len(h) == 5, "a C string appends its length");
    cool_fsb_bytes(h, "\0x", 2);
    check(cool_fsb_len(h) == 7, "a NUL appends as a byte");
    char *s = cool_fsb_fin(h);
    check(s != NULL && memcmp(s, "abcde\0x", 8) == 0, "the finished string holds every byte and a NUL");
    cool_gen_free_at(s, LOC);
    h = cool_fsb_new();
    check(cool_fsb_len(h) == 0, "an empty builder");
    s = cool_fsb_fin(h);
    check(s != NULL && s[0] == 0, "an empty builder finishes as a block holding a NUL");
    cool_gen_free_at(s, LOC);
    return family_end("fsb");
}

/* A path view of exactly total bytes naming name in the scratch directory, padded
   with "./" steps and one more "/" when the count is odd */
static char *edge_path(size_t total, const char *name) {
    char *v = malloc(total);
    size_t at = (size_t)snprintf(v, total, "%s/", tdir);
    size_t pad = total - at - strlen(name);
    if (pad % 2 == 1) {
        v[at++] = '/';
        pad--;
    }
    for (size_t k = 0; k < pad; k += 2) {
        v[at++] = '.';
        v[at++] = '/';
    }
    memcpy(v + at, name, strlen(name));
    return v;
}

/* Reading and writing files, by path views */
static int64_t file_family(void) {
    char path[512];
    tpath(path, sizeof path, "f1");
    int64_t plen = (int64_t)strlen(path);
    check(reference_write_file(path, "hello\n") == 6, "the reference writes six bytes");
    char *want = reference_read_file(path);
    int64_t st = 99;
    char *got = cool_read_file_n(path, plen, &st);
    check(want != NULL && strlen(want) == 6 && got != NULL && st == 6 && memcmp(want, got, 7) == 0,
          "read_file_n against the reference");
    free(want);
    cool_gen_free_at(got, LOC);
    check(cool_write_file_n(path, plen, "world!\n", 7) == 7, "write_file_n writes its length");
    want = reference_read_file(path);
    check(want != NULL && strcmp(want, "world!\n") == 0, "the reference reads the bytes write_file_n wrote");
    free(want);

    // A path view with nothing after it, and one with other bytes after it
    char *pv = view_of(path, (size_t)plen);
    st = 99;
    got = cool_read_file_n(pv, plen, &st);
    check(got != NULL && st == 7 && memcmp(got, "world!\n", 8) == 0, "read_file_n of an unterminated path view");
    cool_gen_free_at(got, LOC);
    check(cool_write_file_n(pv, plen, "abc", 3) == 3, "write_file_n of an unterminated path view");
    free(pv);
    char longer[600];
    snprintf(longer, sizeof longer, "%sXYZ", path);
    st = 99;
    got = cool_read_file_n(longer, plen, &st);
    check(got != NULL && st == 3 && memcmp(got, "abc", 4) == 0, "read_file_n reads only the view of a longer text");
    cool_gen_free_at(got, LOC);

    // A NUL inside a path is refused before C sees it, and writes nothing
    char nulpath[600];
    memcpy(nulpath, path, (size_t)plen);
    memcpy(nulpath + plen, "\0zz", 3);
    st = 99;
    got = cool_read_file_n(nulpath, plen + 3, &st);
    check(got == NULL && st == -2, "read_file_n refuses a NUL in the path");
    check(cool_write_file_n(nulpath, plen + 3, "no", 2) == -2, "write_file_n refuses a NUL in the path");
    want = reference_read_file(path);
    check(want != NULL && strcmp(want, "abc") == 0, "a refused write leaves the file alone");
    free(want);

    // A missing file and the zero path both fail
    char missing[512];
    tpath(missing, sizeof missing, "nope");
    st = 99;
    got = cool_read_file_n(missing, (int64_t)strlen(missing), &st);
    check(got == NULL && st == -1 && reference_read_file(missing) == NULL, "a missing file");
    st = 99;
    got = cool_read_file_n(NULL, 0, &st);
    check(got == NULL && st == -1 && reference_read_file("") == NULL, "the zero path reads nothing");
    check(cool_write_file_n(NULL, 0, "x", 1) == -1 && reference_write_file("", "x") == -1, "the zero path writes nothing");

    // The zero string written over a file truncates it, and an empty file reads as a
    // real block holding a NUL
    char empty[512];
    tpath(empty, sizeof empty, "empty");
    check(reference_write_file(empty, "abc") == 3, "the reference fills the file first");
    check(cool_write_file_n(empty, (int64_t)strlen(empty), NULL, 0) == 0, "write_file_n of the zero string");
    want = reference_read_file(empty);
    check(want != NULL && want[0] == 0, "write_file_n of the zero string empties the file");
    free(want);
    st = 99;
    got = cool_read_file_n(empty, (int64_t)strlen(empty), &st);
    check(got != NULL && st == 0 && got[0] == 0, "an empty file reads as a block holding a NUL");
    cool_gen_free_at(got, LOC);

    // Every byte of the data is written and read back, a NUL included
    char nulfile[512];
    tpath(nulfile, sizeof nulfile, "nul");
    check(cool_write_file_n(nulfile, (int64_t)strlen(nulfile), "a\0b", 3) == 3, "write_file_n writes a NUL");
    st = 99;
    got = cool_read_file_n(nulfile, (int64_t)strlen(nulfile), &st);
    check(got != NULL && st == 3 && memcmp(got, "a\0b", 4) == 0, "read_file_n reads a NUL back");
    cool_gen_free_at(got, LOC);

    // A path past the stack copy goes through the heap copy and fails as too long
    size_t lp = 5000;
    char *lpath = malloc(lp);
    for (size_t k = 0; k + 1 < lp; k += 2) {
        lpath[k] = '.';
        lpath[k + 1] = '/';
    }
    st = 99;
    got = cool_read_file_n(lpath, (int64_t)lp, &st);
    check(got == NULL && st == -1, "a path longer than PATH_MAX fails as a read failure");
    check(cool_write_file_n(lpath, (int64_t)lp, "x", 1) == -1, "a path longer than PATH_MAX fails as a write failure");
    free(lpath);

    // Paths at the stack copy's edge: PATH_MAX - 1 bytes fill it and still open,
    // PATH_MAX bytes take the heap copy and are too long for the kernel
    for (size_t total = PATH_MAX - 1; total <= PATH_MAX; total++) {
        char *view = edge_path(total, total < PATH_MAX ? "lp" : "lpx");
        char *copy = malloc(total + 1);
        memcpy(copy, view, total);
        copy[total] = 0;
        int64_t edge_want = total < PATH_MAX ? 4 : -1;
        int64_t reference_written = reference_write_file(copy, "edge");
        int64_t written = cool_write_file_n(view, (int64_t)total, "edge", 4);
        check(reference_written == edge_want && written == edge_want, "write_file_n at the edge of the stack copy");
        char *reference_text = reference_read_file(copy);
        st = 99;
        got = cool_read_file_n(view, (int64_t)total, &st);
        if (edge_want < 0) {
            check(reference_text == NULL && got == NULL && st == -1, "both reads fail past PATH_MAX");
        } else {
            check(reference_text != NULL && strcmp(reference_text, "edge") == 0 &&
                  got != NULL && st == 4 && memcmp(reference_text, got, 5) == 0,
                  "read_file_n at PATH_MAX - 1 reads");
        }
        free(reference_text);
        cool_gen_free_at(got, LOC);
        free(copy);
        free(view);
    }

    // A directory opens for reading on Linux but its read fails, so it is a read
    // failure, never a short block
    st = 99;
    got = cool_read_file_n(tdir, (int64_t)strlen(tdir), &st);
    check(got == NULL && st == -1, "read_file_n of a directory fails");

    // A failed close is a failed write: a full device takes the open and the
    // buffered bytes, then refuses them when the close flushes
    if (access("/dev/full", W_OK) == 0) {
        check(cool_write_file_n("/dev/full", 9, "abc", 3) == -1, "write_file_n to a full device fails");
    }

    unlink(path);
    unlink(empty);
    unlink(nulfile);
    return family_end("file");
}

static int same_double(double a, double b) {
    return memcmp(&a, &b, sizeof a) == 0;
}

/* Parsing a float: the whole length must parse */
static int64_t parse_family(void) {
    static const char *cases[] = { "3.5", "-0.25", "1e3", "  42", "abc", "", "1.5x", "inf", "0x1p4", "nan", ".", "7." };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        const char *s = cases[i];
        int64_t ok_a = 9;
        int64_t ok_b = 9;
        double a = reference_parse_float(s, &ok_a);
        char *v = view_of(s, strlen(s));
        double b = cool_parse_float_n(v, (int64_t)strlen(s), &ok_b);
        free(v);
        check(ok_a == ok_b && same_double(a, b), "parse_float_n against strtod");
    }
    int64_t ok = 9;
    double d = cool_parse_float_n(&"x3.5y"[1], 3, &ok);
    check(ok == 1 && d == 3.5, "a view inside a longer text parses its own bytes");
    ok = 9;
    d = cool_parse_float_n("3\0", 2, &ok);
    check(ok == 0, "a NUL after the digits fails");
    ok = 9;
    d = cool_parse_float_n("1.5\0" "9", 5, &ok);
    check(ok == 0, "a NUL inside fails");
    ok = 9;
    int64_t ok_t = 9;
    d = cool_parse_float_n(NULL, 0, &ok);
    double t = reference_parse_float("", &ok_t);
    check(ok == 0 && ok_t == 0 && same_double(d, t), "the zero string fails like the empty one");
    static char text[6000];
    memset(text, ' ', 5000);
    memcpy(text + 5000, "2.25", 5);
    ok = 9;
    ok_t = 9;
    char *v = view_of(text, 5004);
    d = cool_parse_float_n(v, 5004, &ok);
    free(v);
    t = reference_parse_float(text, &ok_t);
    check(ok == 1 && ok_t == 1 && d == 2.25 && same_double(d, t), "a text past the stack copy parses");

    // Texts at the stack copy's edge, leading zeros then 2.25: PATH_MAX - 1
    // bytes fill the stack copy with its NUL, PATH_MAX bytes take the heap copy
    for (size_t total = PATH_MAX - 1; total <= PATH_MAX + 1; total++) {
        memset(text, '0', total - 4);
        memcpy(text + total - 4, "2.25", 5);
        ok = 9;
        ok_t = 9;
        v = view_of(text, total);
        d = cool_parse_float_n(v, (int64_t)total, &ok);
        free(v);
        t = reference_parse_float(text, &ok_t);
        check(ok == 1 && ok_t == 1 && d == 2.25 && same_double(d, t), "a text at the edge of the stack copy parses");
    }
    return family_end("parse_float");
}

/* Points stdin at a file holding text */
static void stdin_from(const char *name, const char *text, size_t n) {
    char path[512];
    tpath(path, sizeof path, name);
    FILE *f = fopen(path, "wb");
    if (n > 0) {
        fwrite(text, 1, n, f);
    }
    fclose(f);
    if (!freopen(path, "rb", stdin)) {
        abort();
    }
}

/* Check lines against getline and the whole input against fread */
static int64_t stdin_family(void) {
    static const char text[] = "first line\nsecond\n\nlast with no newline";
    char *lines[8];
    int nl = 0;
    stdin_from("in1", text, sizeof text - 1);
    while (nl < 8) {
        char *line = reference_read_line();
        if (!line) {
            break;
        }
        lines[nl++] = line;
    }
    stdin_from("in1", text, sizeof text - 1);
    int at = 0;
    for (;;) {
        int64_t len = 99;
        char *l = cool_read_line_n(&len);
        if (!l) {
            check(len == -1, "read_line_n at end of input");
            break;
        }
        check(at < nl && len == (int64_t)strlen(lines[at]) && memcmp(l, lines[at], (size_t)len + 1) == 0,
              "read_line_n against getline");
        cool_gen_free_at(l, LOC);
        at++;
    }
    check(at == nl && nl == 4, "read_line_n reads every line");
    for (int i = 0; i < nl; i++) {
        free(lines[i]);
    }
    stdin_from("in2", text, sizeof text - 1);
    char *all = reference_read_all(stdin);
    stdin_from("in2", text, sizeof text - 1);
    int64_t len = 99;
    char *all_n = cool_read_all_n(&len);
    check(all != NULL && all_n != NULL && len == (int64_t)strlen(all) && memcmp(all, all_n, (size_t)len + 1) == 0,
          "read_all_n against fread");
    free(all);
    cool_gen_free_at(all_n, LOC);
    stdin_from("in3", "a\0b\ncd", 6);
    len = 99;
    char *l = cool_read_line_n(&len);
    check(l != NULL && len == 3 && memcmp(l, "a\0b", 4) == 0, "read_line_n keeps a NUL inside a line");
    cool_gen_free_at(l, LOC);
    stdin_from("in3", "a\0b\ncd", 6);
    len = 99;
    all_n = cool_read_all_n(&len);
    check(all_n != NULL && len == 6 && memcmp(all_n, "a\0b\ncd", 7) == 0, "read_all_n keeps every byte");
    cool_gen_free_at(all_n, LOC);
    stdin_from("in4", "", 0);
    len = 99;
    l = cool_read_line_n(&len);
    check(l == NULL && len == -1, "read_line_n of empty input is the end");
    stdin_from("in4", "", 0);
    len = 99;
    all_n = cool_read_all_n(&len);
    check(all_n != NULL && len == 0 && all_n[0] == 0, "read_all_n of empty input is a block holding a NUL");
    cool_gen_free_at(all_n, LOC);
    stdin_from("in5", "\n", 1);
    len = 99;
    l = cool_read_line_n(&len);
    check(l != NULL && len == 0 && l[0] == 0, "an empty line is a block holding a NUL");
    cool_gen_free_at(l, LOC);

    // Lines across the line buffer's first growth at 128 bytes and a long one,
    // each of one repeated byte, against the expected bytes and getline
    static const size_t line_lens[] = { 0, 1, 126, 127, 128, 129, 255, 256, 257, 100000 };
    enum { LINE_N = sizeof line_lens / sizeof line_lens[0] };
    size_t total = 0;
    for (int i = 0; i < LINE_N; i++) {
        total += line_lens[i] + 1;
    }
    char *in = malloc(total);
    size_t pos = 0;
    for (int i = 0; i < LINE_N; i++) {
        memset(in + pos, 'a' + i, line_lens[i]);
        pos += line_lens[i];
        in[pos++] = '\n';
    }
    stdin_from("in6", in, total);
    char *reference_lines[LINE_N];
    for (int i = 0; i < LINE_N; i++) {
        reference_lines[i] = reference_read_line();
    }
    stdin_from("in6", in, total);
    for (int i = 0; i < LINE_N; i++) {
        len = 99;
        l = cool_read_line_n(&len);
        int same = l != NULL && len == (int64_t)line_lens[i] && l[len] == 0;
        for (size_t k = 0; same && k < line_lens[i]; k++) {
            same = l[k] == 'a' + i;
        }
        check(same, "read_line_n of a line across the buffer's growth");
        check(same && reference_lines[i] != NULL && strlen(reference_lines[i]) == line_lens[i] &&
              memcmp(reference_lines[i], l, line_lens[i] + 1) == 0, "read_line_n against getline on a long line");
        cool_gen_free_at(l, LOC);
        free(reference_lines[i]);
    }
    len = 99;
    check(cool_read_line_n(&len) == NULL && len == -1, "the long lines end the input");
    free(in);

    // Inputs across read_all_n's first growth at 1024 bytes
    static const size_t all_lens[] = { 1023, 1024, 1025, 2047, 2048, 2049 };
    for (size_t i = 0; i < sizeof all_lens / sizeof all_lens[0]; i++) {
        char *body = malloc(all_lens[i]);
        for (size_t k = 0; k < all_lens[i]; k++) {
            body[k] = (char)('a' + k % 26);
        }
        stdin_from("in7", body, all_lens[i]);
        len = 99;
        all_n = cool_read_all_n(&len);
        check(all_n != NULL && len == (int64_t)all_lens[i] && memcmp(all_n, body, all_lens[i]) == 0 && all_n[len] == 0,
              "read_all_n across the buffer's growth");
        cool_gen_free_at(all_n, LOC);
        free(body);
    }
    return family_end("stdin");
}

/* The measured length of a C pointer, the zero string's included */
static int64_t strlen0_family(void) {
    check(cool_strlen0(NULL) == 0, "strlen0 of null");
    check(cool_strlen0("") == 0, "strlen0 of the empty string");
    for (int i = 0; i < NUL_FREE_N; i++) {
        check(cool_strlen0(nul_free[i]) == (int64_t)strlen(nul_free[i]), "strlen0 against strlen");
    }
    check(cool_strlen0("ab\0cd") == 2, "strlen0 stops at the first NUL");
    return family_end("strlen0");
}

/* An owned copy of n bytes, always a real block */
static int64_t copy_family(void) {
    int64_t before = cool_heap_live_blocks();
    for (int i = 0; i < NUL_FREE_N; i++) {
        const char *s = nul_free[i];
        size_t n = strlen(s);
        char *v = view_of(s, n);
        char *c = cool_str_copy(v, (int64_t)n);
        free(v);
        check(c != NULL && memcmp(c, s, n + 1) == 0, "str_copy of a view holds its bytes and a NUL");
        check(cool_heap_live_blocks() == before + 1, "str_copy counts one block");
        cool_gen_free_at(c, LOC);
        check(cool_heap_live_blocks() == before, "str_copy frees");
    }
    char *c = cool_str_copy(NULL, 0);
    check(c != NULL && c[0] == 0, "str_copy of the zero string is a block holding a NUL");
    cool_gen_free_at(c, LOC);
    c = cool_str_copy("abc", 0);
    check(c != NULL && c[0] == 0, "str_copy of no bytes is a block holding a NUL");
    cool_gen_free_at(c, LOC);
    c = cool_str_copy("a\0b", 3);
    check(c != NULL && memcmp(c, "a\0b", 4) == 0, "str_copy keeps a NUL");
    cool_gen_free_at(c, LOC);
    check(cool_heap_live_blocks() == before, "str_copy leaves nothing live");
    return family_end("str_copy");
}

/* The C string checks pass every string free of NUL, reading only its bytes */
static int64_t cstring_family(void) {
    for (int i = 0; i < NUL_FREE_N; i++) {
        const char *s = nul_free[i];
        char *v = view_of(s, strlen(s));
        cool_cptr_check(v, (int64_t)strlen(s), LOC);
        cool_cbuf_check(v, (int64_t)strlen(s), LOC);
        free(v);
    }
    cool_cptr_check(NULL, 0, LOC);
    cool_cbuf_check(NULL, 0, LOC);
    cool_cptr_check("a\0b", 1, NULL);
    cool_cbuf_check("a\0b", 1, NULL);
    check(1, "the checks return");
    return family_end("c_string_checks");
}

/* The argv block: one pair per argument, each a static copy no free reclaims */
static int64_t argv_family(void) {
    char *args[] = { "prog", "", "two words", "\xc3\xa9t\xc3\xa9" };
    int64_t before = cool_heap_live_blocks();
    struct cool_str *v = cool_argv_strings(4, args);
    check(v != NULL, "an argv block");
    check(cool_heap_live_blocks() == before, "argv strings are not counted as heap blocks");
    for (int i = 0; v && i < 4; i++) {
        int64_t n = (int64_t)strlen(args[i]);
        const int64_t *hdr = (const int64_t *)v[i].p;
        check(v[i].n == n, "an argv string carries its length");
        check(v[i].p != args[i] && memcmp(v[i].p, args[i], (size_t)n + 1) == 0, "an argv string is a terminated copy");
        check((hdr[-2] & STATIC_TAG) != 0, "an argv string's size word is static");
        check((hdr[-2] & ~STATIC_TAG) == n + 1, "an argv string's size word holds its bytes and the NUL");
        check(hdr[-1] == 0, "an argv string's generation is the untracked zero");
        check((uintptr_t)v[i].p % 16 == 0, "an argv string's payload is aligned");
    }
    if (v) {
        const int64_t *hdr = (const int64_t *)v;
        check((hdr[-2] & STATIC_TAG) != 0, "the pairs block's size word is static");
        check((hdr[-2] & ~STATIC_TAG) == 4 * (int64_t)sizeof(struct cool_str), "the pairs block's size word holds the pairs");
        check(hdr[-1] == 0, "the pairs block's generation is the untracked zero");
        check((uintptr_t)v % 16 == 0, "the pairs block is aligned");
    }
    const int64_t *none = cool_argv_strings(0, NULL);
    check(none != NULL && (none[-2] & STATIC_TAG) != 0, "an empty argv block is still a static block");
    check(cool_heap_live_blocks() == before, "argv blocks leave the live count alone");
    return family_end("argv");
}

/* One completion and one consume through a writer width and a reader width. The
   reader slot starts as sixteen 0xAB bytes, so a width 8 reader that wrote past
   its word shows */
static void pairing(int64_t w, int64_t r, int via, const char *msg, int64_t n) {
    void *f = cool_future_new(8);
    int64_t gen = cool_future_gen(f);
    int64_t elem = 42;
    int64_t got = 0;
    int64_t rc;
    if (w == 8) {
        const char *stage = msg;
        rc = cool_future_complete_w(f, gen, &elem, (void *)&stage, 8);
    } else {
        struct cool_err stage = { msg, n };
        rc = cool_future_complete_w(f, gen, &elem, &stage, 16);
    }
    check(rc == 0, "the first completion wins");
    unsigned char slot[16];
    memset(slot, 0xAB, sizeof slot);
    if (via == 0) {
        cool_future_take_w(f, gen, &got, slot, r);
    } else if (via == 1) {
        check(cool_future_try_w(f, gen, &got, slot, r) == 0, "try_w of a ready future");
    } else if (via == 2) {
        cool_future_wait_w(f, gen, &got, slot, r);
    } else {
        check(cool_future_await_ms_w(f, gen, 50, &got, slot, r) == 0, "await_ms_w of a ready future");
    }
    check(got == 42, "the element crosses");
    if (r == 8) {
        const char *p;
        memcpy(&p, slot, sizeof p);
        check(p == msg, "a width 8 reader gets the message pointer");
        int clean = 1;
        for (size_t k = sizeof p; k < sizeof slot; k++) {
            clean = clean && slot[k] == 0xAB;
        }
        check(clean, "a width 8 reader writes one word");
    } else {
        struct cool_err e;
        memcpy(&e, slot, sizeof e);
        int64_t want = w == 16 ? n : (msg ? (int64_t)strlen(msg) : 0);
        check(e.p == msg, "a width 16 reader gets the message pointer");
        check(e.n == want, "a width 16 reader gets the length");
    }
}

/* The future entries in all four writer and reader pairings, through each reader */
static int64_t future_family(void) {
    check(cool_loop_init() == 0, "the loop starts");
    static const char nulmsg[] = { 'a', 0, 'b' };
    for (int via = 0; via < 4; via++) {
        for (int64_t w = 8; w <= 16; w += 8) {
            for (int64_t r = 8; r <= 16; r += 8) {
                pairing(w, r, via, "boom", 4);
                pairing(w, r, via, NULL, 0);
            }
        }
        pairing(16, 16, via, nulmsg, 3);
        pairing(16, 8, via, nulmsg, 3);
    }

    // Check duplicate completions and the byte past each width 8 result
    void *f = cool_future_new(8);
    int64_t gen = cool_future_gen(f);
    int64_t elem = 7;
    int64_t got = 0;
    const char *stage = "old";
    check(cool_future_complete_w(f, gen, &elem, &stage, 8) == 0, "the width 8 complete");
    check(cool_future_complete_w(f, gen, &elem, &stage, 8) == 1, "a second complete is refused");
    unsigned char slot[16];
    memset(slot, 0xAB, sizeof slot);
    cool_future_take_w(f, gen, &got, slot, 8);
    const char *p;
    memcpy(&p, slot, sizeof p);
    check(got == 7 && p == stage && slot[sizeof p] == 0xAB, "the width 8 take");
    f = cool_future_new(8);
    gen = cool_future_gen(f);
    struct cool_err wide = { "wide", 4 };
    check(cool_future_complete_w(f, gen, &elem, &wide, 16) == 0, "a width 16 complete");
    check(cool_future_complete_w(f, gen, &elem, &wide, 16) == 1, "a second width 16 complete is refused");
    memset(slot, 0xAB, sizeof slot);
    check(cool_future_try_w(f, gen, &got, slot, 8) == 0, "the width 8 try");
    memcpy(&p, slot, sizeof p);
    check(p == wide.p && slot[sizeof p] == 0xAB, "the width 8 try reads one word");
    f = cool_future_new(8);
    gen = cool_future_gen(f);
    check(cool_future_complete_w(f, gen, &elem, &wide, 16) == 0, "a width 16 complete for wait");
    memset(slot, 0xAB, sizeof slot);
    cool_future_wait_w(f, gen, &got, slot, 8);
    memcpy(&p, slot, sizeof p);
    check(p == wide.p && slot[sizeof p] == 0xAB, "the width 8 wait reads one word");
    f = cool_future_new(8);
    gen = cool_future_gen(f);
    check(cool_future_complete_w(f, gen, &elem, &wide, 16) == 0, "a width 16 complete for await_ms");
    memset(slot, 0xAB, sizeof slot);
    check(cool_future_await_ms_w(f, gen, 50, &got, slot, 8) == 0, "the width 8 await_ms");
    memcpy(&p, slot, sizeof p);
    check(p == wide.p && slot[sizeof p] == 0xAB, "the width 8 await_ms reads one word");

    // A pending future answers no error in either width and stays live
    f = cool_future_new(8);
    gen = cool_future_gen(f);
    struct cool_err e;
    memset(slot, 0xAB, sizeof slot);
    got = 5;
    check(cool_future_try_w(f, gen, &got, slot, 16) == 2, "try_w of a pending future");
    memcpy(&e, slot, sizeof e);
    check(got == 0 && e.p == NULL && e.n == 0, "a pending width 16 try answers no error");
    memset(slot, 0xAB, sizeof slot);
    check(cool_future_try_w(f, gen, &got, slot, 8) == 2, "try_w 8 of a pending future");
    memcpy(&p, slot, sizeof p);
    check(p == NULL && slot[sizeof p] == 0xAB, "a pending width 8 try answers one null word");
    memset(slot, 0xAB, sizeof slot);
    check(cool_future_await_ms_w(f, gen, 0, &got, slot, 16) == 2, "await_ms_w times out");
    memcpy(&e, slot, sizeof e);
    check(e.p == NULL && e.n == 0, "a timed out width 16 await answers no error");
    memset(slot, 0xAB, sizeof slot);
    check(cool_future_await_ms_w(f, gen, 0, &got, slot, 8) == 2, "await_ms_w 8 times out");
    memcpy(&p, slot, sizeof p);
    check(p == NULL && slot[sizeof p] == 0xAB, "a timed out width 8 await answers one null word");
    cool_future_release(f, gen);

    // The runtime's own C completers measure their message
    f = cool_future_new(8);
    gen = cool_future_gen(f);
    check(cool_future_complete_c(f, gen, &elem, "channel closed") == 0, "a C completion");
    check(cool_future_complete_c(f, gen, &elem, "late") == 1, "a second C completion is refused");
    memset(slot, 0xAB, sizeof slot);
    cool_future_take_w(f, gen, &got, slot, 16);
    memcpy(&e, slot, sizeof e);
    check(e.p != NULL && e.n == 14 && memcmp(e.p, "channel closed", 14) == 0, "a C completion is measured");
    f = cool_future_new(8);
    gen = cool_future_gen(f);
    check(cool_future_complete_c(f, gen, &elem, NULL) == 0, "a C completion with no error");
    memset(slot, 0xAB, sizeof slot);
    cool_future_take_w(f, gen, &got, slot, 16);
    memcpy(&e, slot, sizeof e);
    check(e.p == NULL && e.n == 0, "a C completion with no error reads as none");

    // A width 16 pair is stored canonical: a null message or a negative length
    // reads back with a length of zero
    static const struct cool_err odd[] = { { NULL, 77 }, { "abc", -5 }, { NULL, -1 } };
    for (size_t i = 0; i < sizeof odd / sizeof odd[0]; i++) {
        f = cool_future_new(8);
        gen = cool_future_gen(f);
        struct cool_err odd_err = odd[i];
        check(cool_future_complete_w(f, gen, &elem, &odd_err, 16) == 0, "an odd width 16 completion");
        memset(slot, 0xAB, sizeof slot);
        cool_future_take_w(f, gen, &got, slot, 16);
        memcpy(&e, slot, sizeof e);
        check(e.p == odd[i].p && e.n == 0, "an odd width 16 error is stored with a length of zero");
    }
    cool_loop_free();
    return family_end("future");
}

/* Whether a fault line read is the one wanted. A heap sites build names the dusk
   call site, the call of rt_n_forms, for a fault that names no location, so there
   the line may carry it before its newline */
static int fault_line_matches(const char *got, const char *want) {
    if (strcmp(got, want) == 0) {
        return 1;
    }
    size_t body = strlen(want) - 1;
    if (strstr(want, " at here.dusk:") != NULL || strncmp(got, want, body) != 0) {
        return 0;
    }
    static const char site[] = " at examples/runtime_n_forms.dusk:15\n";
    return strcmp(got + body, site) == 0;
}

/* Runs fn in a forked child with stderr captured, and checks that it ends with the
   fault status of its class, printing exactly want. The child takes the default
   abort and writes stdout to nowhere, so neither the scratch cleanup nor a stray
   line leaves it. */
static void expect_fault(void (*fn)(void), int status_want, const char *want, const char *what) {
    fflush(stdout);
    fflush(stderr);
    int fds[2];
    if (pipe(fds) != 0) {
        check(0, "a pipe for the fault's stderr");
        return;
    }
    pid_t pid = fork();
    if (pid < 0) {
        check(0, "a child for the fault");
        close(fds[0]);
        close(fds[1]);
        return;
    }
    if (pid == 0) {
        signal(SIGABRT, SIG_DFL);
        close(fds[0]);
        dup2(fds[1], 2);
        close(fds[1]);
        int null = open("/dev/null", O_WRONLY);
        dup2(null, 1);
        fn();
        _exit(0);
    }
    close(fds[1]);
    char buf[1024];
    size_t n = 0;
    for (;;) {
        ssize_t r = read(fds[0], buf + n, sizeof buf - 1 - n);
        if (r <= 0 || n + (size_t)r >= sizeof buf - 1) {
            n += r > 0 ? (size_t)r : 0;
            break;
        }
        n += (size_t)r;
    }
    buf[n] = 0;
    close(fds[0]);
    int status = 0;
    waitpid(pid, &status, 0);
    check(WIFEXITED(status) && WEXITSTATUS(status) == status_want && fault_line_matches(buf, want), what);
}

static const char *FAULT_LOC = "here.dusk:3";
static const char *NULL_FAULT = "fatal: dereference of a null pointer\n";

static void f_cptr_nul_at(void) {
    char *v = view_of("ab\0cd", 5);
    cool_cptr_check(v, 5, FAULT_LOC);
}

static void f_cptr_nul(void) {
    char *v = view_of("\0", 1);
    cool_cptr_check(v, 1, NULL);
}

static void f_cbuf_nul_at(void) {
    char *v = view_of("abcd\0", 5);
    cool_cbuf_check(v, 5, FAULT_LOC);
}

static void f_cbuf_nul(void) {
    char *v = view_of("a\0b", 3);
    cool_cbuf_check(v, 3, NULL);
}

static void f_null_eq(void) {
    cool_str_eq_n(NULL, 3, "abc", 3);
}

static void f_null_eq_right(void) {
    cool_str_eq_n("abc", 3, NULL, 3);
}

static void f_null_concat(void) {
    cool_str_concat_n("a", 1, NULL, 2);
}

static void f_null_hash(void) {
    cool_hash_bytes(NULL, 4);
}

static void f_null_copy(void) {
    cool_str_copy(NULL, 2);
}

static void f_null_cptr(void) {
    cool_cptr_check(NULL, 2, FAULT_LOC);
}

static void f_null_cbuf(void) {
    cool_cbuf_check(NULL, 2, NULL);
}

static void f_null_println(void) {
    cool_println_bytes(NULL, 5);
}

static void f_null_print(void) {
    cool_print_bytes(NULL, 5);
}

static void f_null_eprint(void) {
    cool_eprint_bytes(NULL, 5);
}

static void f_null_fsb(void) {
    void *h = cool_fsb_new();
    cool_fsb_bytes(h, NULL, 5);
}

static void f_null_read_path(void) {
    int64_t st = 0;
    cool_read_file_n(NULL, 5, &st);
}

static void f_null_write_data(void) {
    cool_write_file_n(scratch_paths[0], (int64_t)strlen(scratch_paths[0]), NULL, 3);
}

static void f_null_float(void) {
    int64_t ok = 0;
    cool_parse_float_n(NULL, 3, &ok);
}

static void f_copy_negative(void) {
    cool_str_copy("abc", -1);
}

static void f_width_try(void) {
    cool_loop_init();
    void *f = cool_future_new(8);
    int64_t got = 0;
    unsigned char slot[16];
    cool_future_try_w(f, cool_future_gen(f), &got, slot, 12);
}

static void f_width_complete(void) {
    cool_loop_init();
    void *f = cool_future_new(8);
    int64_t elem = 1;
    struct cool_err e = { NULL, 0 };
    cool_future_complete_w(f, cool_future_gen(f), &elem, &e, 12);
}

static void f_free_argv_pairs(void) {
    char *args[1] = { "x" };
    void *v = cool_argv_strings(1, args);
    cool_gen_free_at(v, FAULT_LOC);
}

static void f_free_argv_string(void) {
    char *args[1] = { "x" };
    struct cool_str *v = cool_argv_strings(1, args);
    cool_gen_free_at((void *)v[0].p, NULL);
}

/* Every misuse the length carrying entries refuse, each by its sentence */
static int64_t fault_family(void) {
    expect_fault(f_cptr_nul_at, 110, "fatal: string holds a NUL byte at offset 2; a C string cannot carry it at here.dusk:3\n",
                 "cptr_check of a NUL names the offset and the place");
    expect_fault(f_cptr_nul, 110, "fatal: string holds a NUL byte at offset 0; a C string cannot carry it\n",
                 "cptr_check of a NUL with no place");
    expect_fault(f_cbuf_nul_at, 110, "fatal: string holds a NUL byte at offset 4; a C string cannot carry it at here.dusk:3\n",
                 "cbuf_check of a NUL names the offset and the place");
    expect_fault(f_cbuf_nul, 110, "fatal: string holds a NUL byte at offset 1; a C string cannot carry it\n",
                 "cbuf_check of a NUL with no place");
    expect_fault(f_null_eq, 102, NULL_FAULT, "str_eq_n of null beside a length");
    expect_fault(f_null_eq_right, 102, NULL_FAULT, "str_eq_n of null on the right beside a length");
    expect_fault(f_null_concat, 102, NULL_FAULT, "str_concat_n of null beside a length");
    expect_fault(f_null_hash, 102, NULL_FAULT, "hash_bytes of null beside a length");
    expect_fault(f_null_copy, 102, NULL_FAULT, "str_copy of null beside a length");
    expect_fault(f_null_cptr, 102, NULL_FAULT, "cptr_check of null beside a length");
    expect_fault(f_null_cbuf, 102, NULL_FAULT, "cbuf_check of null beside a length");
    expect_fault(f_null_println, 102, NULL_FAULT, "println_bytes of null beside a length");
    expect_fault(f_null_print, 102, NULL_FAULT, "print_bytes of null beside a length");
    expect_fault(f_null_eprint, 102, NULL_FAULT, "eprint_bytes of null beside a length");
    expect_fault(f_null_fsb, 102, NULL_FAULT, "fsb_bytes of null beside a length");
    expect_fault(f_null_read_path, 102, NULL_FAULT, "read_file_n of a null path beside a length");
    expect_fault(f_null_write_data, 102, NULL_FAULT, "write_file_n of null data beside a length");
    expect_fault(f_null_float, 102, NULL_FAULT, "parse_float_n of null beside a length");
    expect_fault(f_copy_negative, 110, "fatal: a string length cannot be negative, got -1\n", "str_copy of a negative length");
    expect_fault(f_width_try, 111, "fatal: an error slot is 8 or 16 bytes wide, not 12\n", "try_w of a width of 12");
    expect_fault(f_width_complete, 111, "fatal: an error slot is 8 or 16 bytes wide, not 12\n", "complete_w of a width of 12");
    expect_fault(f_free_argv_pairs, 105,
                 "fatal: free of a string literal or other constant at here.dusk:3; it was never allocated\n",
                 "a free of the argv pairs block");
    expect_fault(f_free_argv_string, 105, "fatal: free of a string literal or other constant; it was never allocated\n",
                 "a free of an argv string");
    return family_end("faults");
}

/* Runs every family and answers how many checks failed */
int64_t rt_n_forms(void) {
    if (!scratch_open()) {
        printf("could not make a scratch directory\n");
        return 1;
    }
    int64_t failed = 0;
    failed += print_family();
    failed += eq_family();
    failed += concat_family();
    failed += hash_family();
    failed += fsb_family();
    failed += file_family();
    failed += parse_family();
    failed += stdin_family();
    failed += strlen0_family();
    failed += copy_family();
    failed += cstring_family();
    failed += argv_family();
    failed += future_family();
    failed += fault_family();
    scratch_close();
    fflush(stdout);
    return failed;
}
