/* Runtime linked into every coolc binary. Names are prefixed cool_ to avoid
   clashing with user symbols. The heap is thread safe: one mutex guards the
   generational free list and the debug tables, and the generation word is
   accessed atomically on both sides of the dereference check, so the check
   machinery itself is never a C level data race.

   No entry the emitted IR calls takes or returns a C struct by value, here or in
   any other runtime source: clang would lower one to an ABI shape no declare the
   compiler writes spells. A string crosses as its two words, a pointer and an
   int64 length, and an error slot, struct cool_err in async.c, crosses only by
   pointer, beside the width the caller's slot holds. */
#include <stdio.h>
#include <stdlib.h>
#include <stddef.h>
#include <stdint.h>
#include <inttypes.h>
#include <limits.h>
#include <string.h>
#include <pthread.h>
#include <sys/stat.h>
#include <errno.h>
#include <dirent.h>
#include <time.h>

#include "cool_fault.h"
#include "ctext.h"
#include "stdc.h"


/* AddressSanitizer's own sign that it instruments this file, which turns the
   generational heap's real free on, see heap_asan.h. No -D is needed, so a hand
   build under the sanitizer gets the same heap the driver's does. */
#if defined(__SANITIZE_ADDRESS__)
#define COOL_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define COOL_ASAN 1
#endif
#endif

static pthread_mutex_t cool_heap_lock = PTHREAD_MUTEX_INITIALIZER;

void cool_gen_fault(void);
void *cool_gen_alloc(int64_t n);

/* The collector's free guard. A collected address must never enter the
   generational free list, so both free paths consult this first and no op on a
   collected pointer. Defined in collect.c; on a program that never mints a
   collected block it returns 0 without taking any lock. */
extern int cool_gc_is_collected(void *p);

/* print writes the value with no newline, println appends one. The builtins
   print and println in the language map to the matching pair per value type. A
   null string prints as empty rather than crashing, since the language's empty
   error carries a null message pointer. */
void cool_print_cstr(const char *s) {
    fputs(s ? s : "", stdout);
}

void cool_println_cstr(const char *s) {
    puts(s ? s : "");
}

/* Flushes buffered stdout so a line printed just before a child process runs
   reaches the shared file descriptor first, keeping the parent's output and the
   child's in order even when stdout is a pipe. dawn uses this before it runs a
   built binary, matching the line-buffered flush the Rust standard library does
   on every newline. */
void cool_flush(void) {
    fflush(stdout);
}

/* Byte counted text writers for char, char array, and char slice printing.
   The buffer is not NUL terminated; exactly n bytes go to the stream, so an
   embedded NUL or a multibyte UTF-8 sequence passes through untouched. */
void cool_print_bytes(const char *p, int64_t n) {
    size_t len = cool_ct_span(p, n);
    if (len > 0) {
        fwrite(p, 1, len, stdout);
    }
}

/* The newline twin of cool_print_bytes, the line printer of a string that carries
   its length: exactly n bytes, then the newline cool_println_cstr's puts writes, so
   the zero string prints an empty line as a null one did. The stream stays locked
   from the first byte to the newline, as puts holds it, so a line another thread
   prints never lands between a text and its newline. */
void cool_println_bytes(const char *p, int64_t n) {
    size_t len = cool_ct_span(p, n);
    flockfile(stdout);
    if (len > 0) {
        fwrite(p, 1, len, stdout);
    }
    fputc('\n', stdout);
    funlockfile(stdout);
}

void cool_eprint_bytes(const char *p, int64_t n) {
    size_t len = cool_ct_span(p, n);
    fflush(stdout);
    if (len > 0) {
        fwrite(p, 1, len, stderr);
    }
}

/* Content equality for the string == and != operators. A null operand reads
   as empty, matching the printers, so the empty error message compares equal
   to "" instead of crashing. One address is equal to itself without reading a
   byte, and two nulls are the one pair that already answered equal through the
   empty reading, so the pointer test changes no answer and skips the walk on
   the interned and self compared cases the compiler asks about most. */
int64_t cool_str_eq(const char *a, const char *b) {
    if (a == b) {
        return 1;
    }
    const char *x = a ? a : "";
    const char *y = b ? b : "";
    return strcmp(x, y) == 0 ? 1 : 0;
}

/* String concatenation for the + operator. The result is a fresh string on
   the generational heap, the same allocation substring returns, so free()
   reclaims it like any other heap string. */
char *cool_str_concat(const char *a, const char *b) {
    const char *x = a ? a : "";
    const char *y = b ? b : "";
    size_t la = strlen(x);
    size_t lb = strlen(y);
    char *out = (char *)cool_gen_alloc((int64_t)(la + lb + 1));
    memcpy(out, x, la);
    memcpy(out + la, y, lb);
    out[la + lb] = 0;
    return out;
}

/* Stderr printers for the printerr builtin. None appends a newline; codegen
   emits the newline as its own segment, so one set serves every call shape.
   Each flushes stdout first, so buffered program output lands before the
   message even when the program aborts right after printing it. */
void cool_eprint_cstr(const char *s) {
    fflush(stdout);
    fputs(s ? s : "", stderr);
}

void cool_eprint_i64(int64_t v) {
    fflush(stdout);
    fprintf(stderr, "%" PRId64, v);
}

void cool_eprint_f64(double v) {
    fflush(stdout);
    fprintf(stderr, "%g", v);
}

/* The unsigned decimal stderr printer. Codegen hands it the same i64 LLVM word the
   signed one takes, already zero extended from the narrower unsigned widths, and
   only the format differs: PRIu64 reads the full 64 bit magnitude, so u64 max
   prints 18446744073709551615 rather than -1. */
void cool_eprint_u64(uint64_t v) {
    fflush(stdout);
    fprintf(stderr, "%" PRIu64, v);
}

/* PARITY: the f-string builder (cool_fsb_i64 / cool_fsb_u64 / cool_fsb_f64 below)
   must render with the same PRId64, PRIu64, and %g formats these printers use, so
   f"{v}" writes the same bytes println("{}", v) does. Change a format here and
   there together. */
void cool_print_i64(int64_t v) {
    printf("%" PRId64, v);
}

void cool_println_i64(int64_t v) {
    printf("%" PRId64 "\n", v);
}

/* The unsigned decimal pair. An unsigned dusk value of any width arrives here
   widened to 64 bits by a zext, so this one entry point serves uint8 through
   uint64 the way cool_print_i64 serves the signed widths. */
void cool_print_u64(uint64_t v) {
    printf("%" PRIu64, v);
}

void cool_println_u64(uint64_t v) {
    printf("%" PRIu64 "\n", v);
}

void cool_print_f64(double v) {
    printf("%g", v);
}

void cool_println_f64(double v) {
    printf("%g\n", v);
}

/* The interpolated string (f-string) builder. An f"..." expression opens one
   builder, appends the rendered bytes of each chunk and hole in order, then
   finishes into a single generational heap string. The scratch buffer is plain
   malloc doubled on demand and freed by cool_fsb_fin after the copy, so only the
   finished string outlives the expression.

   PARITY (keep in lockstep with the print family just above): cool_fsb_i64 formats
   with PRId64, cool_fsb_u64 with PRIu64, and cool_fsb_f64 with %g, byte identical to
   cool_print_i64, cool_print_u64, and cool_print_f64, so f"{v}" writes exactly the
   bytes println("{}", v) writes minus the newline for every printable type. Changing
   a format here means changing it there too. */
typedef struct {
    char *buf;
    size_t len;
    size_t cap;
} cool_fsb;

__attribute__((noreturn)) static void cool_fsb_oom(void) {
    cool_fault(COOL_F_OOM, NULL, "out of memory");
}

static void cool_fsb_reserve(cool_fsb *b, size_t extra) {
    /* The running length plus this append must not wrap size_t; a wrap would let a
       short reserve back a long write and corrupt the heap, so an overflow aborts on
       the OOM path rather than proceeding. */
    if (extra > SIZE_MAX - b->len) {
        cool_fsb_oom();
    }
    size_t need = b->len + extra;
    if (need <= b->cap) {
        return;
    }
    /* Double until the capacity covers need, but never past the point where doubling
       would itself wrap; there it clamps to the exact need, which the guard above
       proved is representable. */
    size_t ncap = b->cap ? b->cap : 64;
    while (ncap < need) {
        if (ncap > SIZE_MAX / 2) {
            ncap = need;
            break;
        }
        ncap *= 2;
    }
    char *nb = (char *)realloc(b->buf, ncap);
    if (!nb) {
        cool_fsb_oom();
    }
    b->buf = nb;
    b->cap = ncap;
}

void *cool_fsb_new(void) {
    cool_fsb *b = (cool_fsb *)malloc(sizeof(cool_fsb));
    if (!b) {
        cool_fsb_oom();
    }
    b->buf = NULL;
    b->len = 0;
    b->cap = 0;
    return b;
}

/* Byte counted append, the char / char array / char slice sink: exactly n bytes,
   so an embedded NUL or a multibyte UTF-8 sequence passes through, matching
   cool_print_bytes. */
void cool_fsb_bytes(void *h, const char *p, int64_t n) {
    size_t len = cool_ct_span(p, n);
    if (len == 0) {
        return;
    }
    cool_fsb *b = (cool_fsb *)h;
    cool_fsb_reserve(b, len);
    memcpy(b->buf + b->len, p, len);
    b->len += len;
}

/* NUL terminated string sink for a chunk constant, a string hole, a rawptr, an
   error message, or a struct's toString result. A null pointer appends nothing,
   matching cool_print_cstr's empty read. */
void cool_fsb_cstr(void *h, const char *s) {
    if (!s) {
        return;
    }
    cool_fsb_bytes(h, s, (int64_t)strlen(s));
}

void cool_fsb_i64(void *h, int64_t v) {
    char tmp[32];
    int n = snprintf(tmp, sizeof(tmp), "%" PRId64, v);
    if (n > 0) {
        cool_fsb_bytes(h, tmp, n);
    }
}

/* The unsigned twin of cool_fsb_i64, PRIu64 against cool_print_u64's PRIu64, so
   f"{v}" and println("{}", v) agree byte for byte on an unsigned value. The 32
   byte scratch covers the widest unsigned decimal, 20 digits plus the NUL. */
void cool_fsb_u64(void *h, uint64_t v) {
    char tmp[32];
    int n = snprintf(tmp, sizeof(tmp), "%" PRIu64, v);
    if (n > 0) {
        cool_fsb_bytes(h, tmp, n);
    }
}

void cool_fsb_f64(void *h, double v) {
    char tmp[64];
    int n = snprintf(tmp, sizeof(tmp), "%g", v);
    if (n > 0) {
        cool_fsb_bytes(h, tmp, n);
    }
}

/* Copies the accumulated bytes into a fresh generational heap string, the same
   allocation class cool_str_concat and substring return, so free() reclaims the
   result like any other heap string. The scratch is released here; the builder
   is single use. */
char *cool_fsb_fin(void *h) {
    cool_fsb *b = (cool_fsb *)h;
    /* The NUL terminator makes the request len + 1; refuse a length that would wrap
       that byte count or overflow the signed size cool_gen_alloc takes, and abort if
       the allocation itself fails, so the terminating store below never lands on a
       null or short buffer. */
    if (b->len >= (size_t)INT64_MAX) {
        cool_fsb_oom();
    }
    char *out = (char *)cool_gen_alloc((int64_t)(b->len + 1));
    if (!out) {
        cool_fsb_oom();
    }
    if (b->len > 0) {
        memcpy(out, b->buf, b->len);
    }
    out[b->len] = 0;
    free(b->buf);
    free(b);
    return out;
}

/* The byte count the builder holds, read before cool_fsb_fin hands back the
   finished string, so an f-string's value carries its length, NUL bytes from a
   char hole or a piece included, with no out slot of its own. */
int64_t cool_fsb_len(void *h) {
    return (int64_t)((cool_fsb *)h)->len;
}

/* The std.logging level word. Default 1 (Info). Relaxed ordering is enough:
   the gate check races with a concurrent set at worst by one message, never a
   torn read, and no other memory depends on the ordering. */
static int64_t cool_log_level = 1;

int64_t cool_log_level_get(void) {
    return __atomic_load_n(&cool_log_level, __ATOMIC_RELAXED);
}

void cool_log_level_set(int64_t l) {
    __atomic_store_n(&cool_log_level, l, __ATOMIC_RELAXED);
}

/* The program image guard, the check that keeps a free of a constant from dying
   by signal. A string literal, and every other constant the compiler parks in the
   program image, carries no allocation header, so the generational retire's read
   of the size word sixteen bytes ahead of the payload and its bump of the
   generation word eight bytes ahead of it land in read only memory and take the
   process down with no name on the fault. The linker names the whole loaded
   image, [__executable_start, _end), and neither the brk heap nor an mmap region
   ever falls inside that range, so an address in it was never handed out by any
   allocator and freeing it is a misuse the runtime can name at the free itself.
   Both symbols are weak, so a linker that does not define them leaves the guard
   inert rather than failing the link.

   wasm has neither symbol, but wasm-ld lays linear memory out with the static
   data and the shadow stack below __heap_base and every malloc above it, the
   stack first layout and the data first one alike, so there the guard is one
   compare against that symbol, which wasi-libc's own allocator reads too. The
   guard compiles out on Mach-O, where a free of a constant keeps its older
   undefined behavior. */
#if defined(__ELF__) && !defined(__wasm__) && !defined(__APPLE__) && \
    (defined(__linux__) || defined(__unix__))
#define COOL_IMAGE_GUARD 1
extern char __executable_start[] __attribute__((weak));
extern char _end[] __attribute__((weak));
#elif defined(__wasm__)
#define COOL_IMAGE_GUARD_WASM 1
extern unsigned char __heap_base;
#endif

/* Every free runs this, and the runtime is compiled with no optimization flag, so
   it is forced inline: a call frame per free is real time in a program that frees
   millions of strings, and the test itself is two comparisons. */
__attribute__((always_inline)) static inline int cool_in_image(const void *p) {
#ifdef COOL_IMAGE_GUARD
    /* Compared as integers rather than as pointers, since the C rule for a
       relational operator covers two pointers into one object and these name
       three unrelated ones. A bound of zero is a symbol the linker did not
       define, and either one missing reads the whole guard inert: a defined
       _end over an undefined start would otherwise call every low address a
       constant. */
    uintptr_t lo = (uintptr_t)(const void *)__executable_start;
    uintptr_t hi = (uintptr_t)(const void *)_end;
    uintptr_t q = (uintptr_t)p;
    return lo != 0 && hi > lo && q - lo < hi - lo;
#elif defined(COOL_IMAGE_GUARD_WASM)
    uintptr_t q = (uintptr_t)p;
    return q != 0 && q < (uintptr_t)&__heap_base;
#else
    (void)p;
    return 0;
#endif
}

/* Reports a free of an address inside the program image. Both free entry points
   test the range before they touch the block, so the misuse aborts by name at the
   free itself instead of faulting namelessly one word ahead of the pointer the
   program handed in. loc is the "path:line" of the free when codegen passed one,
   or null for a caller that has none, which keeps the sentence without a place. */
__attribute__((noreturn)) static void cool_const_free_fault(const char *loc) {
    // The location sits inside the sentence, so the text carries it and the empty
    // location keeps the funnel from naming a second one
    if (loc) {
        cool_fault(COOL_F_BAD_FREE, "", "free of a string literal or other constant at %s; it was never allocated", loc);
    }
    cool_fault(COOL_F_BAD_FREE, NULL, "free of a string literal or other constant; it was never allocated");
}

/* Every block a free can reclaim starts its payload on this boundary: a
   generational payload sits a header and a prefix past what malloc handed back,
   a collected one a header past it, and every header and prefix is a multiple of
   sixteen bytes while C aligns malloc to max_align_t. The minimum keeps a target
   whose malloc promises less from refusing a payload it really handed out. */
#define COOL_PAYLOAD_ALIGN \
    ((uintptr_t)(_Alignof(max_align_t) < 16 ? _Alignof(max_align_t) : 16))

/* Reports a free of an address off that boundary, which no allocation handed out:
   a view into the middle of a block, such as a cstr over ptr_add of a buffer.
   Freeing it would read a header out of the owner's bytes and park the owner's
   middle as a block of its own. loc is the free's "path:line", or null for a
   caller that has none. The test catches an interior address at any offset that
   is not a multiple of the boundary; one at such a multiple, the start of a view
   included, reads as a block start and is the language's honor system. */
__attribute__((noreturn)) static void cool_interior_free_fault(const char *loc) {
    cool_fault(COOL_F_BAD_FREE, loc, "free of a pointer into the middle of a block");
}

/* Lifetime stamps for the string index bound. A block freed and handed out again
   holds a new string at the old address, so a length measured for the old one
   must not answer for it. Every path that retires or reuses a block bumps the
   stamp its payload address hashes to, and a remembered measurement holds only
   while that stamp is unchanged.

   The table is shared by every thread and touched only through relaxed atomics,
   which is enough: a bump is sequenced before the block can be handed out again,
   and the new string reaches another thread only through a hand off that
   synchronizes, so a reader that can see the new string sees the bump. Two
   addresses sharing a slot only cost a rescan, never a fault, since a fault is
   raised only from a fresh scan of the live bytes. */
#define COOL_SX_STAMPS 4096
static uint64_t cool_sx_stamp[COOL_SX_STAMPS];

/* The stamp slot of an address, from the top bits of a multiplicative hash so
   addresses one page or one block apart land in unrelated slots. */
__attribute__((always_inline)) static inline uint64_t *cool_sx_stamp_of(const void *p) {
    uint64_t h = (uint64_t)((uintptr_t)p >> 4) * 0x9E3779B97F4A7C15ull;
    return &cool_sx_stamp[h >> 52];
}

void cool_str_stamp_bump(const void *p) {
    __atomic_fetch_add(cool_sx_stamp_of(p), 1, __ATOMIC_RELAXED);
}

void *cool_alloc(size_t n) {
    return malloc(n);
}

void cool_free(void *p) {
    // A constant was never allocated, so libc has no block to reclaim and the
    // misuse gets a name here rather than an allocator abort or worse.
    if (cool_in_image(p)) {
        cool_const_free_fault(NULL);
    }
    // A collected address is owned by the collector, not libc; freeing one here
    // would hand a live collected block back to the allocator.
    if (cool_gc_is_collected(p)) {
        return;
    }
    // libc may hand this address out again from any thread, so the stamp moves
    // before the block leaves.
    cool_str_stamp_bump(p);
    free(p);
}

/* The Debug allocator, an open addressed table with no cap. */
#include "heap_debug.h"

/* Generational heap for managed pointers. Each managed allocation carries a
   header in front of the data holding the payload size and a generation, with
   the generation in the word right before the data so a check is a single load
   at p minus 8. free bumps the generation and parks the block on the free list
   of its size class. A later allocation of any size in that class reuses the
   block with its now advanced generation, so a stale reference still holding
   the old generation mismatches and faults at its next dereference whatever the
   block was reused for. The generation never resets for a block, which is what
   keeps reuse sound.

   The header is two words, [i64 size][i64 gen], and stays two words. The
   collected heap in collect.c mints blocks with the same shape so one
   dereference check reads either layer, emitted IR reaches the generation at
   payload minus eight, and the payload keeps the sixteen byte alignment malloc
   itself hands back. Everything the allocator learned to do faster below sits
   beside the header, never inside it. */
#define COOL_GEN_HDR 16

/* The size word carries tag bits above the size. Bit 62 is set while the block is
   parked on a free list and cleared when a later allocation hands the block back
   out, so a free of an already parked block is one load and one test rather than
   a walk of the list. Bit 61 marks a block the runtime minted as a constant, an
   argv string, or a block the program leaked through cool_gen_leak_at: it is never
   counted or freed, and a free of it is the named constant fault. Bits 56 to 60 are reserved for a size class. A payload
   size is bounded below them all, which puts the ceiling sixty four petabytes,
   still past anything malloc can answer. */
#define COOL_GEN_FREED_TAG ((int64_t)1 << 62)
#define COOL_GEN_STATIC_TAG ((int64_t)1 << 61)
#define COOL_GEN_SIZE_MAX ((int64_t)1 << 56)

/* Header word addresses from a payload, so the offsets are written once. */
#define COOL_GEN_SIZE_WORD(p) ((int64_t *)((char *)(p) - COOL_GEN_HDR))
#define COOL_GEN_GEN_WORD(p) ((int64_t *)((char *)(p) - 8))

/* Size classes and the parked block lists, then the allocation site prefix. */
#include "heap_class.h"
#include "heap_sites.h"

/* The block registry, its counters, and the collector's snapshot of it, then the
   real free of an AddressSanitizer build. */
#include "heap_registry.h"
#include "heap_asan.h"

/* The parking allocation path: a block of the request's class, reused from its
   class list or minted. Every generational block takes it in a plain build, and
   only the runtime's own records under AddressSanitizer. */
static void *cool_gen_alloc_parked(int64_t size) {
    /* A size the header cannot carry beside its reserved bit is answered the way
       a failed malloc is, since no such allocation could succeed anyway. */
    if (size < 0 || size >= COOL_GEN_SIZE_MAX) {
        return NULL;
    }
    int64_t cls = cool_gen_class(size);
    pthread_mutex_lock(&cool_heap_lock);
    // The site is interned before a parked block changes, so its out of memory
    // fault, which gives the heap lock up, finds every block and counter as it was
    const char *site = NULL;
    int64_t chain = cool_site_take_locked(&site);
    void *p = cool_gen_unpark_locked(cls);
    if (p) {
        /* Writing the new tenant's size clears the parked bit, so the block is
           live again and a free of it is a first free rather than a double. The
           class guarantees the block's capacity covers the size. */
        cool_str_stamp_bump(p);
        *COOL_GEN_SIZE_WORD(p) = size;
        cool_site_put(p, site, chain);
        cool_heap_blocks += 1;
        cool_heap_bytes += size;
        pthread_mutex_unlock(&cool_heap_lock);
        return p;
    }
    pthread_mutex_unlock(&cool_heap_lock);
    int64_t room = cool_gen_cap(cls);
    char *base = malloc(COOL_GEN_PRE + COOL_GEN_HDR + (size_t)room);
    if (!base) {
        return NULL;
    }
    void *q = base + COOL_GEN_PRE + COOL_GEN_HDR;
    int64_t *hdr = COOL_GEN_SIZE_WORD(q);
    hdr[0] = size;
    __atomic_store_n(&hdr[1], cool_gen_first(), __ATOMIC_SEQ_CST);
    cool_gen_mark_record(q);
    pthread_mutex_lock(&cool_heap_lock);
    cool_site_put(q, site, chain);
    cool_reg_add_locked(q, room);
    cool_heap_blocks += 1;
    cool_heap_bytes += size;
    cool_heap_held += room;
    pthread_mutex_unlock(&cool_heap_lock);
    return q;
}

void *cool_gen_alloc(int64_t size) {
#ifdef COOL_ASAN
    return cool_asan_alloc(size);
#else
    return cool_gen_alloc_parked(size);
#endif
}

/* The retire path with the heap lock already held. loc names the free in the
   double free fault, or is null for a caller with no location. The double free
   fault unlocks the heap lock first and comes before any write to the block, so
   the fault hook finds the heap whole and free. */
static void cool_gen_free_locked(void *p, const char *loc) {
    // Double free guard: a block already parked must not be parked again, or a
    // later allocation could hand the same address out twice. The parked bit in
    // the size word answers that in one load, and it answers for every parked
    // block rather than for the prefix a fixed list could hold, so a second free
    // is caught where the old walk could run past it. A managed pointer reaches
    // its own generation check first and faults there; what arrives here is the
    // untracked layer, a raw payload or a generation zero pointer, whose second
    // free this is the only guard for.
    int64_t *hdr = COOL_GEN_SIZE_WORD(p);
    int64_t size = *hdr;
    // A leak may set the static bit between a caller's unlocked test and this
    // lock, so the bit is tested again here, where no leak can move it
    if (size & COOL_GEN_STATIC_TAG) {
        pthread_mutex_unlock(&cool_heap_lock);
        cool_const_free_fault(loc);
    }
    if (size & COOL_GEN_FREED_TAG) {
        pthread_mutex_unlock(&cool_heap_lock);
        cool_fault(COOL_F_DOUBLE_FREE, loc, "double free");
    }
    cool_heap_blocks -= 1;
    if (size >= 0) {
        cool_heap_bytes -= size;
    }
    // The generation bump is atomic because the dereference check reads the
    // word without the heap lock, from any thread.
    int64_t *gen = COOL_GEN_GEN_WORD(p);
    __atomic_fetch_add(gen, 1, __ATOMIC_SEQ_CST);
    *hdr = size | COOL_GEN_FREED_TAG;
    cool_str_stamp_bump(p);
    // A negative size can only come from a corrupt header and belongs to no
    // class, so that block is retired but never handed out again.
    if (size >= 0) {
        cool_gen_park_locked(p, cool_gen_class(size));
    }
}

/* Frees a generational block, naming the free's source line in every fault it
   can raise. Codegen passes the "path:line" of the statement; null keeps the
   sentences without a place. The tests run in this order in every build, and
   none of them reads a prefix word, the index, flags, site, or chain an
   AddressSanitizer or --heap-sites build keeps ahead of the header, so a misuse
   is the same named fault in all three:

     1. null frees nothing;
     2. an address in the program image is a literal or other constant;
     3. an address off the payload boundary points into the middle of a block;
     4. a collected address belongs to the collector, and its free is a no op;
     5. a size word with the static bit is a constant the runtime minted;
     6. then the free proper, the sanitizer's gate and prefix reads included.

   The collected test reads no header, by address range alone, and comes before
   the static test since a collected block's word sixteen bytes ahead is the
   collector's own header rather than a generational size word. So a misaligned
   free into a collected block faults as the interior free it is. */
void cool_gen_free_at(void *p, const char *loc) {
    if (!p) {
        return;
    }
    // A string literal or other constant has no header in front of it, so the
    // retire below would read a size and bump a generation in read only memory.
    if (cool_in_image(p)) {
        cool_const_free_fault(loc);
    }
    if ((uintptr_t)p % COOL_PAYLOAD_ALIGN != 0) {
        cool_interior_free_fault(loc);
    }
    // A collected address is reclaimed by the collector's sweep, never parked on
    // the generational free list, so retiring one here is a no op.
    if (cool_gc_is_collected(p)) {
        return;
    }
    // The size word is the one header word read before the free proper. It is
    // written only under the heap lock, by an allocation, a free, or a leak of
    // this same block. This unlocked read is the fast path for a constant, an argv
    // string or a block leaked earlier; a leak that lands after it is caught by
    // the same test under the lock. The read is atomic, as the leak's write of
    // the bit is, so the two never race.
    if (__atomic_load_n(COOL_GEN_SIZE_WORD(p), __ATOMIC_RELAXED) & COOL_GEN_STATIC_TAG) {
        cool_const_free_fault(loc);
    }
#ifdef COOL_ASAN
    cool_asan_free(p, loc);
#else
    pthread_mutex_lock(&cool_heap_lock);
    cool_gen_free_locked(p, loc);
    pthread_mutex_unlock(&cool_heap_lock);
#endif
}

/* The free with no location, kept for IR that calls it by this name. */
void cool_gen_free(void *p) {
    cool_gen_free_at(p, NULL);
}

/* Reports a leak of an address off the payload boundary, which no allocation
   handed out, so no header sits in front of it to carry the static bit. */
__attribute__((noreturn)) static void cool_interior_leak_fault(const char *loc) {
    cool_fault(COOL_F_BAD_FREE, loc, "leak of a pointer into the middle of a block");
}

/* The leak of a block that passed the null, image, alignment, and collected tests,
   with the heap lock held; unlocks it. A block already static is left as it is,
   and a parked one is a stale pointer. The bit is stored atomically, since the
   free path's fast test reads it with no lock. */
static void *cool_gen_leak_locked(void *p, const char *loc) {
    int64_t *hdr = COOL_GEN_SIZE_WORD(p);
    int64_t size = *hdr;
    if (size & COOL_GEN_STATIC_TAG) {
        pthread_mutex_unlock(&cool_heap_lock);
        return p;
    }
    if (size & COOL_GEN_FREED_TAG) {
        pthread_mutex_unlock(&cool_heap_lock);
        cool_fault(COOL_F_STALE, loc, "use of a freed or stale pointer");
    }
    __atomic_store_n(hdr, size | COOL_GEN_STATIC_TAG, __ATOMIC_RELAXED);
    cool_heap_blocks -= 1;
    if (size >= 0) {
        cool_heap_bytes -= size;
    }
    pthread_mutex_unlock(&cool_heap_lock);
    return p;
}

/* Gives up ownership of a generational block for good: its size word takes the
   static bit, so the block is never released, never parked, and never handed out
   again. loc is the "path:line" of the leak, or null. Returns p, so a caller can
   use the result where it used the argument.

   This entry trusts p the way a free of a raw pointer does, the honor system: a
   stale pointer to a block handed out again marks the new tenant, and an interior
   pointer on a sixteen byte boundary marks the owner's bytes. It is for the
   runtime's own C callers; a leak of a managed pointer goes through
   cool_gen_leak_gen_at, which checks the generation the pointer carries.

   What is already static comes back unchanged with nothing written: null, an
   address in the program image (a literal), a block the collector owns, which the
   collector already keeps for as long as anything reaches it, and a block whose
   static bit is set, an argv string or a block leaked before. So a second leak is
   a no op, and a leak never writes into read only memory.

   Once the bit is set:

     - a free of the block is the named constant fault, tested before any other
       word of the header is read and again under the heap lock, so the free
       never reaches the heap, the parked list, or libc in any build, even when
       it races the leak;
     - the block leaves the live counters, and the heap report and the report of a
       --heap-sites build skip it, so a leaked block is never listed as a leak;
     - the block stays in the registry, which is the collector's root set, so a
       collected block it points at is still marked, and the collector never
       reclaims a generational block in any case.

   The bit is written under the heap lock, the lock every other writer of the size
   word holds, so two threads leaking one block at once agree: the first sets the
   bit and the second finds it set. A block already freed is a stale pointer. */
void *cool_gen_leak_at(void *p, const char *loc) {
    if (!p || cool_in_image(p)) {
        return p;
    }
    if ((uintptr_t)p % COOL_PAYLOAD_ALIGN != 0) {
        cool_interior_leak_fault(loc);
    }
    if (cool_gc_is_collected(p)) {
        return p;
    }
    pthread_mutex_lock(&cool_heap_lock);
    return cool_gen_leak_locked(p, loc);
}

/* The leak of a managed pointer: p with the generation gen it carries, the word
   the dereference check compares. The generation is read under the heap lock, so
   a pointer to a block freed, or freed and handed out again, is the stale fault
   rather than a mark on whatever block holds the address now, and an interior
   pointer, whose word eight bytes ahead is the owner's payload, fails the same
   test. A generation of 0 is the untracked layer, which carries no generation to
   compare, and leaks on the honor system cool_gen_leak_at keeps. A collected
   block is checked the same way and handed back, the collector's to keep. */
void *cool_gen_leak_gen_at(void *p, int64_t gen, const char *loc) {
    if (!p || cool_in_image(p)) {
        return p;
    }
    if ((uintptr_t)p % COOL_PAYLOAD_ALIGN != 0) {
        cool_interior_leak_fault(loc);
    }
    int64_t *g = COOL_GEN_GEN_WORD(p);
    if (cool_gc_is_collected(p)) {
        if (gen != 0 && __atomic_load_n(g, __ATOMIC_SEQ_CST) != gen) {
            cool_fault(COOL_F_STALE, loc, "use of a freed or stale pointer");
        }
        return p;
    }
    pthread_mutex_lock(&cool_heap_lock);
    if (gen != 0 && __atomic_load_n(g, __ATOMIC_SEQ_CST) != gen) {
        pthread_mutex_unlock(&cool_heap_lock);
        cool_fault(COOL_F_STALE, loc, "use of a freed or stale pointer");
    }
    return cool_gen_leak_locked(p, loc);
}

/* The leak with no location. */
void *cool_gen_leak(void *p) {
    return cool_gen_leak_at(p, NULL);
}

/* Whether p names memory no free releases: an address in the program image, or a
   generational block whose size word carries the static bit. Null and a collected
   block answer 0. */
int64_t cool_gen_is_static(void *p) {
    if (!p) {
        return 0;
    }
    if (cool_in_image(p)) {
        return 1;
    }
    if ((uintptr_t)p % COOL_PAYLOAD_ALIGN != 0 || cool_gc_is_collected(p)) {
        return 0;
    }
    pthread_mutex_lock(&cool_heap_lock);
    int64_t size = *COOL_GEN_SIZE_WORD(p);
    pthread_mutex_unlock(&cool_heap_lock);
    return (size & COOL_GEN_STATIC_TAG) ? 1 : 0;
}

/* The runtime's own generation checked records, a future or a thread's join
   record, are allocated and freed through these rather than through the program's
   entry points. In this build they are the same heap, the same classes, the same
   registry, and the same counters, so a record the program never awaited or
   joined shows as a live block. They are named apart because a retired record's
   generation is still read as defined behavior, a late complete or a second
   join, so under AddressSanitizer, where the program's blocks really go back to
   libc, these stay on the parking path. */
void *cool_handle_alloc(int64_t size) {
    return cool_gen_alloc_parked(size);
}

void cool_handle_free(void *p) {
#ifdef COOL_ASAN
    if (!p) {
        return;
    }
    pthread_mutex_lock(&cool_heap_lock);
    cool_gen_record_check_locked(p);
    cool_gen_free_locked(p, NULL);
    pthread_mutex_unlock(&cool_heap_lock);
#else
    cool_gen_free_at(p, NULL);
#endif
}

/* Checks the remembered generation and retires the block in one critical
   section, copying `n` payload bytes out first while the block is still live.
   join uses this so two threads joining copies of one handle cannot both pass
   the check and double retire: the loser sees the bumped generation under the
   same lock and faults. A mismatch never returns.

   This carries no collected free guard, unlike cool_gen_free and cool_free.
   Only join records, generational blocks, flow here, so a collected address
   never reaches it. It is the adjacent variant slot: if a collected block could
   ever be retired this way, the guard would have to run before the heap lock is
   taken, since the guard takes the collector lock and the lock order is
   collector then heap. Guarding it here now, with no caller, would only invite
   that inversion, so it stays unguarded until a caller needs it. */
int64_t cool_gen_retire_checked(void *p, int64_t gen, void *out, int64_t n) {
    if (!p) {
        return 1;
    }
    pthread_mutex_lock(&cool_heap_lock);
    cool_gen_record_check_locked(p);
    int64_t *g = COOL_GEN_GEN_WORD(p);
    if (gen != 0 && __atomic_load_n(g, __ATOMIC_SEQ_CST) != gen) {
        pthread_mutex_unlock(&cool_heap_lock);
        cool_gen_fault();
    }
    memcpy(out, p, (size_t)n);
    cool_gen_free_locked(p, NULL);
    pthread_mutex_unlock(&cool_heap_lock);
    return 0;
}

/* The heap gauge: counter reads and the live report. */
#include "heap_gauge.h"

__attribute__((noreturn)) void cool_gen_fault(void) {
    cool_fault(COOL_F_STALE, NULL, "use of a freed or stale pointer");
}

/* Reports a dereference of a null managed pointer. The untracked generation
   zero path skips the header check, so codegen tests for null there and calls
   this, keeping the named fault contract instead of dying by raw signal. */
__attribute__((noreturn)) void cool_null_fault(void) {
    cool_fault(COOL_F_NULL, NULL, "dereference of a null pointer");
}

/* Reports an array or slice index outside its bounds. Codegen emits a check
   before each array or slice index and calls this on a miss, so an out of range
   access traps instead of reading or writing past the end. */
__attribute__((noreturn)) void cool_bounds_fault(void) {
    cool_fault(COOL_F_BOUNDS, NULL, "index out of bounds");
}

/* Location carrying fault variants. Codegen interns one "path:line" constant
   per fault site and passes it here, so a runtime fault names the statement
   that raised it instead of leaving a binary-wide search. */
__attribute__((noreturn)) void cool_bounds_fault_at(const char *loc) {
    cool_fault(COOL_F_BOUNDS, loc, "index out of bounds");
}

__attribute__((noreturn)) void cool_gen_fault_at(const char *loc) {
    cool_fault(COOL_F_STALE, loc, "use of a freed or stale pointer");
}

__attribute__((noreturn)) void cool_null_fault_at(const char *loc) {
    cool_fault(COOL_F_NULL, loc, "dereference of a null pointer");
}

__attribute__((noreturn)) void cool_shift_fault_at(const char *loc) {
    cool_fault(COOL_F_SHIFT, loc, "shift amount out of range");
}

/* Reports a call through a function value that holds no function. Codegen tests
   the code pointer before every indirect call and calls this on null, so the
   empty value faults by name instead of jumping to address zero. */
__attribute__((noreturn)) void cool_fnval_fault_at(const char *loc) {
    cool_fault(COOL_F_EMPTY_CALL, loc, "call of an empty function value");
}

/* Reports a method call on an interface value that holds no implementation.
   Codegen tests the dispatch table pointer before it loads a method slot and
   calls this on null. */
__attribute__((noreturn)) void cool_iface_fault_at(const char *loc) {
    cool_fault(COOL_F_EMPTY_CALL, loc, "method call on an empty interface value");
}

/* Reports a shift amount at or above the operand width. LLVM shifts are poison
   at such an amount, so codegen guards every dynamic shift and calls this on a
   miss, trapping loudly rather than silently masking to a wrong value. */
__attribute__((noreturn)) void cool_shift_fault(void) {
    cool_fault(COOL_F_SHIFT, NULL, "shift amount out of range");
}

/* Reports an integer division or remainder by zero. LLVM's sdiv, udiv, srem, and
   urem are undefined at a zero divisor, a SIGFPE at -O0 and a silently wrong value
   once the optimizer reasons from it, so codegen tests every divisor that is not a
   nonzero constant and calls this on a zero. */
__attribute__((noreturn)) void cool_div_zero_fault_at(const char *loc) {
    cool_fault(COOL_F_ARITHMETIC, loc, "division by zero");
}

/* Reports a signed division or remainder of the width's lowest value by -1. The
   quotient is one past the width's highest value, and LLVM leaves both forms
   undefined there, so codegen tests the pair before every signed division whose
   divisor is not a constant other than -1 and calls this on a match. */
__attribute__((noreturn)) void cool_div_overflow_fault_at(const char *loc) {
    cool_fault(COOL_F_ARITHMETIC, loc, "integer overflow in division");
}

/* The string index bound. s[i] on a string is legal when i is at most the offset
   of the string's first NUL: s[len] reads the NUL, the language's own walk, and
   anything past it faults. Measuring that offset at every index would make a
   forward walk quadratic, so each thread remembers, for eight strings it indexed
   recently, how many leading bytes it has already seen free of NUL, and scans only
   past that, at least doubling the window each time, so a walk costs at most twice
   its length in scanned bytes and a logarithmic number of slow calls.

   A remembered measurement can only let an index through. A fault is raised only
   after a fresh scan of the bytes as they are at that moment finds a NUL before
   the index, so a stale or racing measurement can miss a fault but can never
   fault a correct program. A string is immutable, so a measurement goes stale
   only when its block is retired and the address handed out again, which the
   retire stamps catch, or when bytes are rewritten through a raw pointer under a
   live view, the residual the language states.

   The eight entries are four sets of two ways, with one bit per set naming the
   way used less recently. Two ways mean two strings walked together, the shape of
   every comparison, never evict each other wherever they sit. The set mixes
   address bits from above the page offset with those below it, since every block
   large enough to be mapped on its own starts at the same offset into its page,
   and bits below the page would put all of those in one set. */
#define COOL_SX_SETS 4
#define COOL_SX_WAYS 2
#define COOL_SX_WINDOW 64

typedef struct {
    const char *p;
    uint64_t k;
    uint64_t stamp;
    uint64_t *slot;
    int32_t exact;
    int32_t immortal;
} cool_sx_entry;

static __thread cool_sx_entry cool_sx_cache[COOL_SX_SETS * COOL_SX_WAYS];
static __thread uint8_t cool_sx_older[COOL_SX_SETS];

__attribute__((always_inline)) static inline uint32_t cool_sx_set(const char *s) {
    uintptr_t q = (uintptr_t)s;
    return (uint32_t)((q >> 4) ^ (q >> 12) ^ (q >> 20)) & (COOL_SX_SETS - 1);
}

/* The entry for s: the way of its set already holding it, or else the way used
   less recently, which the caller overwrites. Either becomes the more recent. */
static cool_sx_entry *cool_sx_pick(const char *s) {
    uint32_t set = cool_sx_set(s);
    cool_sx_entry *ways = &cool_sx_cache[set * COOL_SX_WAYS];
    uint32_t way = cool_sx_older[set];
    if (ways[0].p == s) {
        way = 0;
    } else if (ways[1].p == s) {
        way = 1;
    }
    cool_sx_older[set] = (uint8_t)(way ^ 1);
    return &ways[way];
}

/* Records that the first k bytes of s are free of NUL, measured under stamp st,
   with exact set when the byte at k is known to be the NUL. */
static void cool_sx_note(cool_sx_entry *e, const char *s, uint64_t k, int exact, uint64_t *slot,
                         uint64_t st) {
    e->p = s;
    e->k = k;
    e->exact = exact;
    e->slot = slot;
    e->stamp = st;
    e->immortal = cool_in_image(s);
}

/* The only place an index is found out of bounds: a fresh scan of the live bytes
   up to u. Finding no NUL means the bytes grew under a view since they were last
   measured, and the longer run is remembered. */
static int cool_sx_confirm(cool_sx_entry *e, const char *s, uint64_t u, uint64_t *slot, uint64_t st) {
    if (strnlen(s, (size_t)u) < (size_t)u) {
        return 0;
    }
    cool_sx_note(e, s, u, 0, slot, st);
    return 1;
}

/* Whether s[i] is in bounds, for an index the fast path could not answer. The
   stamp is read before any byte is scanned, so a retire racing the scan leaves
   the entry stale rather than trusted. A negative index is out of bounds without
   a scan; an index the address space cannot hold is too. */
static __attribute__((noinline)) int cool_sx_measure(const char *s, int64_t i) {
    if (i < 0 || (uint64_t)i >= (uint64_t)SIZE_MAX) {
        return 0;
    }
    uint64_t u = (uint64_t)i;
    uint64_t *slot = cool_sx_stamp_of(s);
    uint64_t st = __atomic_load_n(slot, __ATOMIC_RELAXED);
    cool_sx_entry *e = cool_sx_pick(s);
    int known = e->p == s && (e->immortal || e->stamp == st);
    if (known && u <= e->k) {
        return 1;
    }
    if (known && e->exact) {
        return cool_sx_confirm(e, s, u, slot, st);
    }
    uint64_t k = known ? e->k : 0;
    uint64_t want = u - k;
    if (want < k) {
        want = k;
    }
    if (want < COOL_SX_WINDOW) {
        want = COOL_SX_WINDOW;
    }
    uint64_t r = (uint64_t)strnlen(s + k, (size_t)want);
    cool_sx_note(e, s, k + r, r < want, slot, st);
    if (u <= k + r) {
        return 1;
    }
    return cool_sx_confirm(e, s, u, slot, st);
}

/* Checks one string index before it is read. Codegen calls this ahead of the
   element address with the path:line of the index, so the fault names it. */
void cool_str_index_at(const char *s, int64_t i, const char *loc) {
    if (!s) {
        cool_null_fault_at(loc);
    }
    uint32_t set = cool_sx_set(s);
    const cool_sx_entry *ways = &cool_sx_cache[set * COOL_SX_WAYS];
    uint32_t way = ways[0].p == s ? 0 : 1;
    const cool_sx_entry *e = &ways[way];
    if (e->p == s && (uint64_t)i <= e->k &&
        (e->immortal || __atomic_load_n(e->slot, __ATOMIC_RELAXED) == e->stamp)) {
        cool_sx_older[set] = (uint8_t)(way ^ 1);
        return;
    }
    if (!cool_sx_measure(s, i)) {
        cool_bounds_fault_at(loc);
    }
}

/* Integer exponent by repeated squaring, entirely in uint64_t so the wrap is
   defined and matches the bare `mul` codegen emits. The result starts at 1, so
   `0 ** 0` is 1, the Rust pow convention. A negative exponent is meaningless for
   an integer result and faults by name rather than returning a wrong value. */
int64_t cool_pow_i64(int64_t base, int64_t exp) {
    if (exp < 0) {
        cool_fault(COOL_F_ARITHMETIC, NULL, "negative exponent in integer '**'");
    }
    uint64_t result = 1;
    uint64_t b = (uint64_t)base;
    uint64_t e = (uint64_t)exp;
    while (e > 0) {
        if (e & 1) {
            result *= b;
        }
        e >>= 1;
        if (e > 0) {
            b *= b;
        }
    }
    return (int64_t)result;
}

uint64_t cool_pow_u64(uint64_t base, uint64_t exp) {
    uint64_t result = 1;
    uint64_t b = base;
    uint64_t e = exp;
    while (e > 0) {
        if (e & 1) {
            result *= b;
        }
        e >>= 1;
        if (e > 0) {
            b *= b;
        }
    }
    return result;
}

/* Copies a NUL terminated buffer into a generationally allocated buffer and
   frees the temporary, so a string handed back to the language can be freed with
   the same generational heap as every other allocation. Returns NULL, after
   freeing the temporary, when the allocation fails. */
static char *cool_gen_dup(char *tmp, size_t len) {
    char *out = (char *)cool_gen_alloc((int64_t)len + 1);
    if (out) {
        memcpy(out, tmp, len + 1);
    }
    free(tmp);
    return out;
}

/* File I/O. read slurps a whole file into a generationally allocated NUL
   terminated buffer, returning NULL on any failure so the caller's error channel
   can fire. The caller owns the buffer and frees it with the language `free`,
   which routes to the same generational heap. write truncates the file and
   writes the NUL terminated data, returning the byte count or -1 on failure. */
char *cool_read_file(const char *path) {
    FILE *f = fopen(path, "rbe");
    if (!f) {
        return NULL;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return NULL;
    }
    long n = ftell(f);
    if (n < 0 || (int64_t)n >= INT64_MAX) {
        fclose(f);
        return NULL;
    }
    rewind(f);
    char *buf = (char *)cool_gen_alloc((int64_t)n + 1);
    if (!buf) {
        fclose(f);
        return NULL;
    }
    size_t rd = fread(buf, 1, (size_t)n, f);
    fclose(f);
    buf[rd] = '\0';
    return buf;
}

int64_t cool_write_file(const char *path, const char *data) {
    /* The zero string names no file, and as data it is the empty string */
    if (!path) {
        return -1;
    }
    if (!data) {
        data = "";
    }
    FILE *f = fopen(path, "wbe");
    if (!f) {
        return -1;
    }
    size_t len = strlen(data);
    size_t wr = fwrite(data, 1, len, f);
    fclose(f);
    if (wr != len) {
        return -1;
    }
    return (int64_t)wr;
}

/* The byte size of a regular file, or -1 when it cannot be stat'd. The bootstrap
   front end reads a source into a NUL terminated buffer but a source may hold an
   embedded NUL, so the true byte length comes from the file's size rather than
   from scanning to the first NUL. */
int64_t cool_file_size(const char *path) {
    struct stat st;
    if (stat(path, &st) != 0) {
        return -1;
    }
    return (int64_t)st.st_size;
}

int64_t cool_is_file(const char *path) {
    struct stat st;
    if (stat(path, &st) != 0) {
        return 0;
    }
    return S_ISREG(st.st_mode) ? 1 : 0;
}

/* std.fs shims. dusk never learns struct stat's, DIR's, or dirent's own
   layout: every shim below hands back plain int64/char* scalars only, the
   same discipline cool_file_size and cool_is_file already follow above.

   A second, quieter rule shapes cool_dir_open and cool_dir_next in
   particular: dusk's == rejects every pointer type outright, "pointers do
   not compare; compare the values they point to" (see check_binary in the
   sema layer), so a dusk wrapper has no way to test a returned *void or
   *raw T against NULL the way C would. Any shim that can fail hands the
   failure back through a separate int64 status instead of a nullable
   pointer: cool_dir_open's DIR* rides home as the bit pattern in an int64
   out-param, and cool_dir_next fills a caller-supplied buffer and returns a
   byte length, rather than returning a possibly-NULL char*. */

/* Fills out_size, out_mode, and out_mtime from one stat() call on path, each
   a plain int64 word so the dusk side never reads struct stat's own layout.
   st_mode carries the raw mode word, type bits and permission bits together
   (POSIX S_IFREG/S_IFDIR/S_IRWXU and friends); st_mtime is seconds since the
   epoch, UTC. Returns 0 on success or -1 on failure, leaving errno set for
   cool_errno to report. */
int64_t cool_stat(const char *path, int64_t *out_size, int64_t *out_mode, int64_t *out_mtime) {
    struct stat st;
    if (stat(path, &st) != 0) {
        return -1;
    }
    *out_size = (int64_t)st.st_size;
    *out_mode = (int64_t)st.st_mode;
    *out_mtime = (int64_t)st.st_mtime;
    return 0;
}

/* Opens a directory stream and hands the DIR* back through out_handle as its
   raw bit pattern, an opaque int64 token good only for cool_dir_next and
   cool_dir_close to cast back; see the note above for why a nullable
   pointer return will not do. Returns 0 on success or -1 on failure with
   errno set, and out_handle is only meaningful on the success path. */
int64_t cool_dir_open(const char *path, int64_t *out_handle) {
    DIR *d = opendir(path);
    if (!d) {
        return -1;
    }
    *out_handle = (int64_t)(intptr_t)d;
    return 0;
}

/* Reads the next entry of the stream named by handle_bits into buf, a
   caller supplied buffer of at least cap bytes, and returns the NUL
   excluded byte length written. A name longer than cap - 1 bytes is
   truncated to fit; cap is expected sized well past NAME_MAX so this never
   fires in practice. Returns -1 at a clean end of stream and -2 on a hard
   read error (errno set): POSIX folds both cases into one NULL return from
   readdir and tells them apart only through whether errno moved, so this
   shim clears errno before the call and checks it after, same as
   cool_dir_next's caller would have to if this were left to dusk itself. */
int64_t cool_dir_next(int64_t handle_bits, char *buf, int64_t cap) {
    DIR *d = (DIR *)(intptr_t)handle_bits;
    errno = 0;
    struct dirent *ent = readdir(d);
    if (!ent) {
        return errno != 0 ? -2 : -1;
    }
    if (cap <= 0) {
        return -2;
    }
    size_t len = strlen(ent->d_name);
    size_t room = (size_t)cap - 1;
    size_t n = len < room ? len : room;
    memcpy(buf, ent->d_name, n);
    buf[n] = '\0';
    return (int64_t)n;
}

/* Closes a directory stream opened by cool_dir_open. 0 on success, -1 on
   failure with errno set. */
int64_t cool_dir_close(int64_t handle_bits) {
    DIR *d = (DIR *)(intptr_t)handle_bits;
    if (closedir(d) != 0) {
        return -1;
    }
    return 0;
}

/* std.os's errstr: the C library's text for the errno value code, copied into buf,
   a caller supplied buffer of cap bytes, NUL terminated and cut to fit. strerror_r
   writes into the caller's own buffer, so two threads asking at once never share
   one, where strerror's static buffer is overwritten by the next call on any
   thread. The text's length, or -1 for a cap of 0 or less. */
int64_t cool_os_strerror(int64_t code, char *buf, int64_t cap) {
    if (cap <= 0) {
        return -1;
    }
    char local[256];
    const char *text = local;
    local[0] = 0;
#if defined(__GLIBC__) && defined(_GNU_SOURCE)
    text = strerror_r((int)code, local, sizeof local);
#else
    if (strerror_r((int)code, local, sizeof local) != 0) {
        snprintf(local, sizeof local, "Unknown error %d", (int)code);
    }
#endif
    size_t len = strlen(text);
    if (len > (size_t)cap - 1) {
        len = (size_t)cap - 1;
    }
    memcpy(buf, text, len);
    buf[len] = 0;
    return (int64_t)len;
}

/* Nanoseconds since the Unix epoch, UTC, off CLOCK_REALTIME: whole seconds
   times one billion plus the nanosecond remainder. The one shim std.time's
   now_unix/now_ms/now_ns and its pure dusk civil calendar all derive
   from. */
int64_t cool_unix_now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    return (int64_t)ts.tv_sec * 1000000000LL + (int64_t)ts.tv_nsec;
}

char *cool_realpath(const char *path) {
    char *tmp = realpath(path, NULL);
    if (!tmp) {
        char *empty = (char *)cool_gen_alloc(1);
        if (!empty) {
            cool_fault(COOL_F_OOM, NULL, "out of memory");
        }
        empty[0] = '\0';
        return empty;
    }
    return cool_gen_dup(tmp, strlen(tmp));
}

/* The longest environment variable name cool_env_n looks up, in bytes. The name is
   copied onto the stack to gain the NUL getenv reads up to, so the bound is the
   stack buffer's size less that NUL. */
#define COOL_ENV_NAME_MAX 4095

/* Looks up an environment variable by a NUL terminated name and returns getenv's
   own pointer, borrowed from the environment and never copied, or NULL when the
   variable is unset. std.os takes this path only for a name too long for
   cool_env_n's stack buffer, after copying the name onto the heap itself. */
const char *cool_env(const char *name) {
    return getenv(name);
}

/* Looks up the environment variable named by the n bytes at p, a string that need
   not end in a NUL, with no heap allocation: the name is copied into a stack buffer
   to gain its NUL, and getenv's pointer comes back borrowed, NULL when the variable
   is unset. A name holding a NUL byte, or one longer than COOL_ENV_NAME_MAX, names
   no variable getenv could find and answers NULL too; std.os tests both before the
   call, so the NULL here only keeps a direct caller from a cut short lookup. The
   pointer is good until the environment next changes, so the caller reads it at
   once. */
const char *cool_env_n(const char *p, int64_t n) {
    char name[COOL_ENV_NAME_MAX + 1];
    if (n < 0 || n > COOL_ENV_NAME_MAX || (n > 0 && !p)) {
        return NULL;
    }
    if (n > 0 && memchr(p, 0, (size_t)n)) {
        return NULL;
    }
    if (n > 0) {
        memcpy(name, p, (size_t)n);
    }
    name[n] = 0;
    return getenv(name);
}

/* Whether the environment variable named by the n bytes at p is set, an empty value
   included, by cool_env_n's rules: 1 when set, 0 when not. The language has no
   comparison on a raw pointer, so set and unset are read apart here rather than from
   cool_env_n's NULL, which a string made over it reads as empty either way. */
int64_t cool_env_n_has(const char *p, int64_t n) {
    return cool_env_n(p, n) ? 1 : 0;
}

/* The C library's errno, read right after the foreign call that may have set
   it. errno is thread local in a pthreads build, so this reads the calling
   thread's own value with no lock and no race against another thread's call.
   dusk itself never sets errno; it only ever reads back what the most recent
   foreign call, strerror among them, left there. */
int64_t cool_errno(void) {
    return (int64_t)errno;
}

/* Idempotent library initialization for an exported C entry point. Every
   export's prologue calls this; pthread_once runs the body exactly once no
   matter how many entry points a C host calls or from how many threads. Today
   the body has nothing to do, since the reactor's SIGPIPE-ignore constructor
   already fires at load, but the hook exists so future load-time setup never
   changes the exported ABI. */
static pthread_once_t cool_lib_once = PTHREAD_ONCE_INIT;

static void cool_lib_init_impl(void) {
}

void cool_lib_init(void) {
    pthread_once(&cool_lib_once, cool_lib_init_impl);
}

/* Formats v as %.17g into buf, whose capacity cap includes the terminating NUL,
   and returns the byte count written without the NUL. %.17g round-trips a double
   through decimal on glibc, so the text is faithful but not the shortest form.
   A cap of zero or one, or a formatting failure, writes nothing meaningful and
   returns zero; a value that would overflow buf is truncated and the written
   length is reported. This backs json number emission. */
/* A polynomial rolling hash over a NUL terminated string's bytes, the key hash the
   generic map builds on. It reproduces the dusk hash `h = h*31 + c` exactly: each
   byte reads unsigned, the accumulator wraps in uint64_t the same way dusk's int64
   wraps in two's complement, and the final bit pattern reinterprets as int64_t, so a
   string key probes to the identical slot the old pure dusk hash reached. The zero
   string, a null pointer, hashes as the empty string it compares equal to, so a map
   keyed by strings finds one under the other. */
int64_t cool_hash_str(const char *s) {
    uint64_t h = 0;
    const unsigned char *p = (const unsigned char *)(s ? s : "");
    while (*p != 0) {
        h = h * 31u + (uint64_t)(*p);
        p++;
    }
    return (int64_t)h;
}

/* The byte length of a dusk string a for loop or a range slice measures. The zero
   string is a null pointer and reads as empty everywhere, so it measures 0, and the
   loop over it takes no pass. Codegen calls this only for a string that is not a
   literal; a literal keeps the plain strlen. */
int64_t cool_text_len(const char *s) {
    return s ? (int64_t)strlen(s) : 0;
}

int64_t cool_f64_str(double v, char *buf, int64_t cap) {
    if (cap <= 0 || cap > INT_MAX) {
        return 0;
    }
    int n = snprintf(buf, (size_t)cap, "%.17g", v);
    if (n < 0) {
        buf[0] = '\0';
        return 0;
    }
    if (n >= cap) {
        return cap - 1;
    }
    return (int64_t)n;
}

/* The IEEE 754 bit pattern of a double, reinterpreted as a signed 64 bit
   integer. The bootstrap compiler emits a float constant as the hex of these
   bits, matching the host compiler which lowers a float literal as 0x{:016X} of
   f64::to_bits, so both stages produce the same textual IR for the same constant.
   The copy through memcpy is the strict aliasing safe reinterpret. */
int64_t cool_f64_bits(double x) {
    int64_t bits;
    memcpy(&bits, &x, sizeof(bits));
    return bits;
}

/* The errno a nonblocking descriptor sets when a read or write would have had to
   wait. EWOULDBLOCK is the same value on every platform dusk builds for, so one
   test covers both; the value differs between Linux (11) and the BSDs (35), which
   is why the library asks instead of carrying the number. */
int64_t cool_os_eagain(void) {
    return EAGAIN;
}

/* The inverse of cool_f64_bits: the double whose IEEE bits are the given
   integer, through memcpy. The float printer's test corpus builds its hard
   cases from bits, since a float literal has no exponent form. */
double cool_f64_from_bits(int64_t bits) {
    double x;
    memcpy(&x, &bits, sizeof(x));
    return x;
}

/* The std.io descriptor shims. Descriptor 1 goes through the C stdout stream
   and descriptor 2 flushes stdout and then writes the C stderr stream, so a
   Writer over either interleaves with println and printerr in program order;
   every other descriptor is a plain write(2) loop. Both paths retry EINTR and
   keep going after a short write until every byte is out, returning the count
   written; a count short of n means the OS failed with errno set (EAGAIN on a
   nonblocking descriptor, EPIPE on a closed pipe since SIGPIPE is ignored
   process wide, EBADF, ENOSPC). A write(2) that returns 0 for a positive count
   would spin, so it is reported as EIO. */
#include <unistd.h>
int64_t cool_io_write(int64_t fd, const void *buf, int64_t n) {
    if (n <= 0) {
        return 0;
    }
    if (fd == 1 || fd == 2) {
        FILE *stream = stdout;
        if (fd == 2) {
            fflush(stdout);
            stream = stderr;
        }
        const char *sp = (const char *)buf;
        size_t got = 0;
        for (;;) {
            errno = 0;
            got += fwrite(sp + got, 1, (size_t)n - got, stream);
            if (got >= (size_t)n) {
                break;
            }
            if (errno == EINTR) {
                clearerr(stream);
                continue;
            }
            if (errno == 0) {
                errno = EIO;
            }
            break;
        }
        return (int64_t)got;
    }
    const char *p = (const char *)buf;
    int64_t done = 0;
    while (done < n) {
        ssize_t w = write((int)fd, p + done, (size_t)(n - done));
        if (w < 0) {
            if (errno == EINTR) {
                continue;
            }
            return done;
        }
        if (w == 0) {
            errno = EIO;
            return done;
        }
        done += (int64_t)w;
    }
    return done;
}

/* One read(2) on fd, retried on EINTR: the count read, 0 at end of stream, or
   -1 with errno set (EAGAIN included). Descriptor 0 is read directly, not
   through the C stdin buffer, so a program picks either this path or the
   read_line builtin for its whole run. */
int64_t cool_io_read(int64_t fd, void *buf, int64_t cap) {
    if (cap <= 0) {
        return 0;
    }
    for (;;) {
        ssize_t r = read((int)fd, buf, (size_t)cap);
        if (r < 0 && errno == EINTR) {
            continue;
        }
        return (int64_t)r;
    }
}

/* Flush the C stream behind descriptor 1 or 2; every other descriptor is
   unbuffered here and flushes as a no op. 0, or -1 with errno set. */
int64_t cool_io_flush(int64_t fd) {
    FILE *stream = NULL;
    if (fd == 1) {
        stream = stdout;
    } else if (fd == 2) {
        stream = stderr;
    } else {
        return 0;
    }
    while (fflush(stream) != 0) {
        if (errno != EINTR) {
            return -1;
        }
        clearerr(stream);
    }
    return 0;
}

/* close(2); an EINTR return counts as closed, the Linux rule cool_fd_close in
   reactor.c follows. 0, or -1 with errno set. The dusk side never passes 0, 1,
   or 2. */
int64_t cool_io_close(int64_t fd) {
    if (close((int)fd) < 0 && errno != EINTR) {
        return -1;
    }
    return 0;
}

/* The bit pattern a float32 constant rounds to, returned as the double that
   equals that float, reinterpreted as a signed 64 bit integer. The host compiler
   lowers every float constant, float32 and float64 alike, as the f64 bits of the
   parsed value and narrows a float32 later with an fptrunc, so a byte for byte
   match of the emitted constant token uses cool_f64_bits. This shim rounds x to
   float first, (double)(float)x, so a consumer that needs the post rounding value
   a float32 literal actually holds, the exact double a float constant equals, has
   it directly. */
int64_t cool_f32_bits(double x) {
    float f = (float)x;
    double d = (double)f;
    int64_t bits;
    memcpy(&bits, &d, sizeof(bits));
    return bits;
}

/* Read one line from stdin into a freshly malloc'd NUL terminated buffer with
   the trailing newline stripped, returning NULL at end of input so the caller's
   error channel fires. Reads byte by byte through fgetc, so it needs no feature
   macros and behaves the same whether stdin is a terminal, a pipe, or a file. An
   empty line returns "", distinct from the NULL that marks end of input. */
char *cool_read_line(void) {
    size_t cap = 128;
    size_t len = 0;
    char *buf = malloc(cap);
    if (!buf) {
        return NULL;
    }
    int c = fgetc(stdin);
    if (c == EOF) {
        free(buf);
        return NULL;
    }
    while (c != EOF && c != '\n') {
        if (len + 1 >= cap) {
            cap *= 2;
            char *nb = realloc(buf, cap);
            if (!nb) {
                free(buf);
                return NULL;
            }
            buf = nb;
        }
        buf[len] = (char)c;
        len++;
        c = fgetc(stdin);
    }
    buf[len] = '\0';
    return cool_gen_dup(buf, len);
}

/* Read all of stdin into a freshly malloc'd NUL terminated buffer, returning
   NULL only on allocation failure. Empty stdin reads as the empty string, not an
   error, since the whole of an empty stream is nothing. */
char *cool_read_all(void) {
    size_t cap = 1024;
    size_t len = 0;
    char *buf = malloc(cap);
    if (!buf) {
        return NULL;
    }
    int c = fgetc(stdin);
    while (c != EOF) {
        if (len + 1 >= cap) {
            cap *= 2;
            char *nb = realloc(buf, cap);
            if (!nb) {
                free(buf);
                return NULL;
            }
            buf = nb;
        }
        buf[len] = (char)c;
        len++;
        c = fgetc(stdin);
    }
    buf[len] = '\0';
    return cool_gen_dup(buf, len);
}

/* Parse a base 10 floating point number, setting *ok to 1 on success and 0 when
   the string is empty or has trailing characters strtod did not consume. The
   value is returned through the result and the validity through *ok, so the
   caller can build a (float64, error) pair. */
double cool_parse_float(const char *s, int64_t *ok) {
    /* The zero string is empty, so it is no number */
    if (!s || s[0] == '\0') {
        *ok = 0;
        return 0.0;
    }
    char *end;
    double v = strtod(s, &end);
    if (*end != '\0') {
        *ok = 0;
        return 0.0;
    }
    *ok = 1;
    return v;
}

/* The length carrying string entries. A string reaches each as its two words, a
   data pointer and a byte count, so a NUL is a byte like any other and a view
   need not end in one. Every entry answers a length of zero, or below, before it
   touches the pointer, so the zero string, a null pointer and a length of zero,
   reads as empty; a null pointer beside a positive length is the named null
   fault rather than a read of address zero. An owned result is never null: a
   zero length result is a real one byte block holding the NUL, and every result
   holds a NUL at its length. Each allocation goes through cool_gen_alloc, so a
   --heap-sites build records it under the call site codegen bracketed. */

/* The byte count an entry may read from p is ctext.h's cool_ct_span: zero for a
   length of zero or below, the named null fault for a null pointer beside a
   positive length, and a fault for a length past this target's memory. */

/* A fresh generational string of len bytes plus the NUL after them, written by
   the caller. Out of memory is fatal, so no owned result is ever null. */
static char *cool_str_mint(size_t len) {
    if (len >= (size_t)INT64_MAX) {
        cool_fsb_oom();
    }
    char *out = (char *)cool_gen_alloc((int64_t)len + 1);
    if (!out) {
        cool_fsb_oom();
    }
    out[len] = 0;
    return out;
}

/* Equality by length first, then by address, then by bytes, so two strings of
   different lengths compare without a read and a string equals itself without
   one. A NUL compares as a byte, and the zero string equals "". */
int64_t cool_str_eq_n(const char *a, int64_t la, const char *b, int64_t lb) {
    size_t x = cool_ct_span(a, la);
    (void)cool_ct_span(b, lb);
    // The lengths compare as the int64 values the strings carry, before any
    // narrowing to a byte count
    int64_t wa = la > 0 ? la : 0;
    int64_t wb = lb > 0 ? lb : 0;
    if (wa != wb) {
        return 0;
    }
    if (wa == 0 || a == b) {
        return 1;
    }
    return memcmp(a, b, x) == 0 ? 1 : 0;
}

/* The + operator: a fresh string of both halves' bytes and a NUL, two zero
   strings included. */
char *cool_str_concat_n(const char *a, int64_t la, const char *b, int64_t lb) {
    size_t x = cool_ct_span(a, la);
    size_t y = cool_ct_span(b, lb);
    if (x > (size_t)INT64_MAX - 1 - y) {
        cool_fsb_oom();
    }
    char *out = cool_str_mint(x + y);
    if (x > 0) {
        memcpy(out, a, x);
    }
    if (y > 0) {
        memcpy(out + x, b, y);
    }
    return out;
}

/* The hash builtin over a string's bytes, h = h * 31 + byte over the length in
   uint64_t, so on a string free of NUL it equals cool_hash_str to the bit and a
   map keyed by strings probes the slots it always did. */
int64_t cool_hash_bytes(const char *p, int64_t n) {
    size_t len = cool_ct_span(p, n);
    const unsigned char *q = (const unsigned char *)p;
    uint64_t h = 0;
    for (size_t i = 0; i < len; i++) {
        h = h * 31u + (uint64_t)q[i];
    }
    return (int64_t)h;
}

/* An owned copy of n bytes at p with a NUL after them, the zero length copy a one
   byte block. A negative count names no bytes and faults by name. */
char *cool_str_copy(const char *p, int64_t n) {
    if (n < 0) {
        cool_fault(COOL_F_CBOUNDARY, NULL, "a string length cannot be negative, got %" PRId64, n);
    }
    size_t len = cool_ct_span(p, n);
    char *out = cool_str_mint(len);
    if (len > 0) {
        memcpy(out, p, len);
    }
    return out;
}

/* The length of a C string measured once, the zero string's for null. */
int64_t cool_strlen0(const char *p) {
    return p ? (int64_t)strlen(p) : 0;
}

/* The NUL test of a string about to cross to C as a C string. A C string ends at
   its first NUL, so a NUL inside the length would hand C a shorter text than the
   program holds; that is a fault naming the offset, never a silent cut. */
static void cool_nul_check(const char *p, int64_t n, const char *loc) {
    size_t len = cool_ct_span(p, n);
    if (len == 0) {
        return;
    }
    const char *z = memchr(p, 0, len);
    if (!z) {
        return;
    }
    int64_t at = (int64_t)(z - p);
    cool_fault(COOL_F_CBOUNDARY, loc, "string holds a NUL byte at offset %" PRId64 "; a C string cannot carry it", at);
}

/* The check of cptr, which hands C a string's own bytes in place. */
void cool_cptr_check(const char *p, int64_t n, const char *loc) {
    cool_nul_check(p, n, loc);
}

/* The check of cbuf, which hands C a terminated copy of a string's bytes. */
void cool_cbuf_check(const char *p, int64_t n, const char *loc) {
    cool_nul_check(p, n, loc);
}

/* The fault of str_from_raw, str_copy_from, and str_adopt handed bytes no string can
   be made of: a negative count, which names no bytes at all, a count the program wrote
   unsigned past the largest length, or a count above 0 at a null pointer, which holds
   none. The lowering branches here only for one of the three. */
__attribute__((noreturn)) void cool_str_bytes_fault_at(int64_t n, int64_t is_unsigned, const char *loc) {
    if (n < 0 && is_unsigned) {
        cool_fault(COOL_F_CBOUNDARY, loc, "a string length cannot exceed %" PRId64 ", got %" PRIu64, INT64_MAX,
                   (uint64_t)n);
    }
    if (n < 0) {
        cool_fault(COOL_F_CBOUNDARY, loc, "a string length cannot be negative, got %" PRId64, n);
    }
    cool_fault(COOL_F_CBOUNDARY, loc, "a null pointer holds no bytes, got a length of %" PRId64, n);
}

/* The check an address sanitized build runs on str_adopt: the adopted buffer must
   hold its n bytes and a NUL after them, so the read of byte n is where the
   sanitizer reports a buffer too short, and a byte there that is not 0 is a fault
   naming the call. The zero string, a null pointer with no bytes, adopts nothing. */
void cool_adopt_check(const char *p, int64_t n, const char *loc) {
    if (!p && n == 0) {
        return;
    }
    if (!p) {
        cool_null_fault_at(loc);
    }
    if (p[n] != 0) {
        cool_fault(COOL_F_CBOUNDARY, loc, "str_adopt takes a buffer with a NUL after its %" PRId64 " bytes", n);
    }
}

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

/* A text that carries its length is copied into a NUL terminated buffer for a C
   call by ctext.h's cool_ct_text, the caller's stack buffer of cap bytes when it
   fits and a malloc'd one otherwise, and released by cool_ct_done. A text holding
   a NUL answers null, so the caller refuses it before C sees a shorter text. */

/* Reads a whole file named by a C path into a generational buffer with a NUL
   after its bytes, writing the byte count read through len. Null on any failure,
   as cool_read_file answers, and also where that twin answers a short buffer:
   when the read itself fails, a directory on some filesystems among them. */
static char *cool_slurp_file(const char *path, int64_t *len) {
    FILE *f = fopen(path, "rbe");
    if (!f) {
        return NULL;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return NULL;
    }
    long n = ftell(f);
    if (n < 0 || (int64_t)n >= INT64_MAX) {
        fclose(f);
        return NULL;
    }
    rewind(f);
    char *buf = (char *)cool_gen_alloc((int64_t)n + 1);
    if (!buf) {
        fclose(f);
        return NULL;
    }
    size_t rd = fread(buf, 1, (size_t)n, f);
    int failed = ferror(f);
    fclose(f);
    if (failed) {
        cool_gen_free_at(buf, NULL);
        return NULL;
    }
    buf[rd] = '\0';
    *len = (int64_t)rd;
    return buf;
}

/* read_file over a path that carries its length. The path is copied into a
   terminated buffer before C sees it, so a view with no NUL after it opens the
   file it names. *status_len is the byte count read on success, -1 for a read
   failure, and -2 for a path holding a NUL, which is refused before any open;
   the result is null exactly when the status is negative. Every byte of the file
   is in the result, a NUL included, and a NUL follows them. */
char *cool_read_file_n(const char *path, int64_t n, int64_t *status_len) {
    char stack[PATH_MAX];
    char *cpath = cool_ct_text(stack, sizeof stack, path, n);
    if (!cpath) {
        *status_len = -2;
        return NULL;
    }
    int64_t len = -1;
    char *buf = cool_slurp_file(cpath, &len);
    cool_ct_done(cpath, stack);
    *status_len = buf ? len : -1;
    return buf;
}

/* write_file over a path and data that both carry their lengths: truncates the
   file and writes exactly dn bytes, NUL bytes included. Returns the count
   written, -1 on failure, the close included, and -2 for a path holding a NUL,
   refused before any open, so a NUL can never truncate the path into another
   file's name. */
int64_t cool_write_file_n(const char *path, int64_t pn, const char *data, int64_t dn) {
    char stack[PATH_MAX];
    char *cpath = cool_ct_text(stack, sizeof stack, path, pn);
    if (!cpath) {
        return -2;
    }
    size_t len = cool_ct_span(data, dn);
    FILE *f = fopen(cpath, "wbe");
    cool_ct_done(cpath, stack);
    if (!f) {
        return -1;
    }
    size_t wr = len > 0 ? fwrite(data, 1, len, f) : 0;
    // The bytes may sit in the stream's buffer until the close writes them, so
    // a failed close is a failed write, a full device among them
    int closed = fclose(f);
    if (wr != len || closed != 0) {
        return -1;
    }
    return (int64_t)wr;
}

/* parse_float over a text that carries its length. The whole length must parse,
   as cool_parse_float requires of the text up to its NUL; a NUL inside the length
   is a byte strtod cannot consume, so the text fails as unparsable. */
double cool_parse_float_n(const char *s, int64_t n, int64_t *ok) {
    char stack[PATH_MAX];
    char *text = cool_ct_text(stack, sizeof stack, s, n);
    *ok = 0;
    if (!text) {
        return 0.0;
    }
    double v = 0.0;
    if (text[0] != '\0') {
        char *end;
        double d = strtod(text, &end);
        if (*end == '\0') {
            *ok = 1;
            v = d;
        }
    }
    cool_ct_done(text, stack);
    return v;
}

/* read_line with the line's length written through len: one line of stdin, the
   newline stripped and every other byte kept, a NUL included. At end of input,
   or when memory runs out, the result is null and *len is -1; an empty line is a
   one byte block holding the NUL. */
char *cool_read_line_n(int64_t *len) {
    *len = -1;
    size_t cap = 128;
    size_t n = 0;
    char *buf = malloc(cap);
    if (!buf) {
        return NULL;
    }
    int c = fgetc(stdin);
    if (c == EOF) {
        free(buf);
        return NULL;
    }
    while (c != EOF && c != '\n') {
        if (n + 1 >= cap) {
            cap *= 2;
            char *nb = realloc(buf, cap);
            if (!nb) {
                free(buf);
                return NULL;
            }
            buf = nb;
        }
        buf[n] = (char)c;
        n++;
        c = fgetc(stdin);
    }
    buf[n] = '\0';
    char *out = cool_gen_dup(buf, n);
    if (out) {
        *len = (int64_t)n;
    }
    return out;
}

/* read_all with the byte count written through len: all of stdin, every byte
   kept. Empty input is a one byte block holding the NUL; the result is null and
   *len is -1 only when memory runs out. */
char *cool_read_all_n(int64_t *len) {
    *len = -1;
    size_t cap = 1024;
    size_t n = 0;
    char *buf = malloc(cap);
    if (!buf) {
        return NULL;
    }
    int c = fgetc(stdin);
    while (c != EOF) {
        if (n + 1 >= cap) {
            cap *= 2;
            char *nb = realloc(buf, cap);
            if (!nb) {
                free(buf);
                return NULL;
            }
            buf = nb;
        }
        buf[n] = (char)c;
        n++;
        c = fgetc(stdin);
    }
    buf[n] = '\0';
    char *out = cool_gen_dup(buf, n);
    if (out) {
        *len = (int64_t)n;
    }
    return out;
}

/* One string of an argv block, the layout of a dusk string */
typedef struct {
    const char *p;
    int64_t n;
} cool_argv_str;

/* A static block of size bytes: this build's whole prefix, zero filled, so every
   word an AddressSanitizer or --heap-sites build reads ahead of a header lies
   inside the block, then the header, [size | static][generation 0], then the
   zeroed payload. The static bit turns a free of it into the named constant
   fault, and generation zero is the untracked sentinel. It is not counted by the
   gauge or entered in the registry, so a heap report and the live counters show
   only what the program allocated. */
static char *cool_static_mint(size_t size) {
    if (size >= (size_t)COOL_GEN_SIZE_MAX) {
        cool_fsb_oom();
    }
    char *base = calloc(1, COOL_GEN_PRE + COOL_GEN_HDR + size);
    if (!base) {
        cool_fsb_oom();
    }
    char *q = base + COOL_GEN_PRE + COOL_GEN_HDR;
    *COOL_GEN_SIZE_WORD(q) = (int64_t)size | COOL_GEN_STATIC_TAG;
    *COOL_GEN_GEN_WORD(q) = 0;
    return q;
}

/* The strings main(argc, argv) hands a program: one static block of argc pairs
   and, per argument, its bytes and a NUL copied once into a static block of
   their own, so no free reclaims the pairs or a string, and each such free is the
   named constant fault. An empty argv is still a block, so the result is never
   null. */
void *cool_argv_strings(int32_t argc, char **argv) {
    int64_t count = argc > 0 ? (int64_t)argc : 0;
    size_t slots = (size_t)(count > 0 ? count : 1);
    if (slots > ((size_t)COOL_GEN_SIZE_MAX - 1) / sizeof(cool_argv_str)) {
        cool_fsb_oom();
    }
    cool_argv_str *v = (cool_argv_str *)cool_static_mint(slots * sizeof(cool_argv_str));
    for (int64_t i = 0; i < count; i++) {
        const char *a = argv[i] ? argv[i] : "";
        size_t len = strlen(a);
        if (len >= (size_t)COOL_GEN_SIZE_MAX - 1) {
            cool_fsb_oom();
        }
        char *q = cool_static_mint(len + 1);
        memcpy(q, a, len);
        v[i].p = q;
        v[i].n = (int64_t)len;
    }
    return v;
}

/* Resolves the absolute path of the running executable into buf, returning the
   byte length written (no NUL counted) or -1 when the platform offers no way
   to ask. Linux reads the /proc/self/exe symlink; Apple asks the loader. The
   compiler uses this to find its stdlib and runtime beside a packaged install,
   the same walk the seed compiler does through current_exe. */
#if defined(__linux__)
#include <unistd.h>
int64_t cool_exe_path(char *buf, int64_t cap) {
    ssize_t n = readlink("/proc/self/exe", buf, (size_t)(cap - 1));
    if (n < 0) {
        return -1;
    }
    buf[n] = '\0';
    return (int64_t)n;
}
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
int64_t cool_exe_path(char *buf, int64_t cap) {
    uint32_t size = (uint32_t)cap;
    if (_NSGetExecutablePath(buf, &size) != 0) {
        return -1;
    }
    return (int64_t)strlen(buf);
}
#else
int64_t cool_exe_path(char *buf, int64_t cap) {
    (void)buf;
    (void)cap;
    return -1;
}
#endif
