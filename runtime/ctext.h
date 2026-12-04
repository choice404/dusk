/* ctext.h: a string that carries its length, made into a C string for one call.
   A dusk string reaches C as a data pointer and a byte count and need not end in a
   NUL, while a C path, name, or argument ends at its first NUL. The helpers here
   copy the bytes into a terminated buffer, the caller's stack buffer when the text
   fits and a malloc'd one otherwise, and refuse a text holding a NUL rather than
   hand C a shorter one than the program holds.

   Each helper is static inline, so every source that includes this file has its
   own copy and no symbol leaves it. They behave exactly as runtime.c's own
   cool_n_span, cool_ctext, and cool_ctext_done, which they mirror byte for byte in
   what they print. Their faults go through the fault funnel, cool_fault.h, with
   the classes OutOfMemory and CBoundary, so they end the process with 109 and 110
   where runtime.c's still abort. linux.c copies every text it hands the kernel
   through cool_ct_text, and process.c measures each builder text with cool_ct_span
   before a copy of its own, whose failure is a refusal rather than a fault. */

#ifndef COOL_CTEXT_H
#define COOL_CTEXT_H

#include <inttypes.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cool_fault.h"

extern void cool_null_fault(void);

/* Out of memory while making a C string, the line runtime.c's builders print. */
__attribute__((noreturn)) static inline void cool_ct_oom(void) {
    cool_fault(COOL_F_OOM, NULL, "out of memory");
}

/* The byte count a helper may read from p: zero for a length of zero or below,
   before p is touched, so the zero string reads as empty; a null p beside a
   positive length is the named null fault rather than a read of address zero. On
   a target whose size_t is narrower than a length, a length past it names more
   bytes than memory holds and faults rather than narrowing. */
static inline size_t cool_ct_span(const char *p, int64_t n) {
    if (n <= 0) {
        return 0;
    }
    if (!p) {
        cool_null_fault();
    }
#if INT64_MAX > SIZE_MAX
    if ((uint64_t)n > (uint64_t)SIZE_MAX) {
        cool_fault(COOL_F_CBOUNDARY, NULL, "a string length of %" PRId64 " bytes does not fit this target's memory", n);
    }
#endif
    return (size_t)n;
}

/* The n bytes at p as a NUL terminated C string: in stack, of cap bytes, when the
   text and its NUL fit, else in a malloc'd buffer cool_ct_done releases. Answers
   null when the text holds a NUL, so the caller refuses it with its own status
   before C sees a shorter text. */
static inline char *cool_ct_text(char *stack, size_t cap, const char *p, int64_t n) {
    size_t len = cool_ct_span(p, n);
    if (len > 0 && memchr(p, 0, len)) {
        return NULL;
    }
    char *buf = stack;
    if (len >= cap) {
        buf = malloc(len + 1);
        if (!buf) {
            cool_ct_oom();
        }
    }
    if (len > 0) {
        memcpy(buf, p, len);
    }
    buf[len] = 0;
    return buf;
}

/* Releases a cool_ct_text buffer that did not fit the stack. */
static inline void cool_ct_done(char *buf, char *stack) {
    if (buf && buf != stack) {
        free(buf);
    }
}

#endif
