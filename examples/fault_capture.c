#include <stdint.h>

/* The C library's _exit and abort, defined by the program's own C source under
   those symbols, and each returning where the C library's never does. The C names
   differ from the symbols, so the compiler gives neither the C library's meaning:
   both are plain functions that return. A dusk export cannot take either name. */
void fault_capture_exit(int code) __asm__("_exit");
void fault_capture_abort(void) __asm__("abort");

static int64_t fault_capture_calls;

/* The funnel's call to end the process lands here and comes back. */
void fault_capture_exit(int code) {
    (void)code;
    fault_capture_calls++;
}

/* Under DUSK_FAULT=abort the funnel's abort lands here and comes back. */
void fault_capture_abort(void) {
    fault_capture_calls++;
}
