/* wasm-only runtime shims for the browser playground (wasm32-wasip1).

   Compiled into the dusk.wasm build in place of the runtime pieces wasi-libc
   cannot provide. The playground runs only `check` and `build` (IR emit, no
   link), so every function here is either never reached on that path (the
   process and shell layer) or a safe generational-only degradation (the
   collected heap, which the compiler never uses and whose collect.c is native
   only: its root scan needs the thread's real stack bounds and a register spill
   into the scanned frame, neither of which wasm's separate value stack gives
   it). The compiler only emits IR for wasm; the wasi link that consumes
   this file happens outside it, with collect.c left out of that link's source
   list. The whole body is fenced to the wasm target, so a native link that
   sweeps the runtime directory with a glob, the bootstrap and the packaging
   both do, compiles this file to an empty object instead of colliding with
   collect.c and libc. */

#include <errno.h>
#include <stdio.h>
#include <stdint.h>

#ifdef __wasm__

/* The fault funnel runtime.c's checks call. On wasm it writes the line and traps;
   no hook can be claimed. */
#include "fault_impl.h"

/* Process and shell layer: absent from wasi-libc. These back std.os's run and
   std.process, which the playground never invokes; each answers the failure its
   native twin would, with no child started and errno ENOSYS, so the error text
   names the missing layer and never a stale errno. */
int64_t cool_os_system_n(const char *cmd, int64_t n) {
    (void)cmd;
    (void)n;
    errno = ENOSYS;
    return -1;
}
int64_t cool_popen_n(const char *cmd, int64_t n, int64_t *out_handle) {
    (void)cmd;
    (void)n;
    *out_handle = 0;
    errno = ENOSYS;
    return -1;
}
int64_t cool_fgets(int64_t handle, char *buf, int64_t cap) {
    (void)handle;
    (void)buf;
    (void)cap;
    errno = EBADF;
    return -1;
}
int64_t cool_pclose(int64_t handle) {
    (void)handle;
    errno = EBADF;
    return -1;
}
int64_t cool_proc_id(void) {
    return 1;
}
int64_t cool_proc_parent_id(void) {
    return 0;
}
int64_t cool_proc_uid(void) {
    return 0;
}
int64_t cool_proc_euid(void) {
    return 0;
}

/* Collected heap: collect.c is excluded from the wasm build. The compiler never
   mints a collector<T>, so the anchor prologue every main carries is a no-op
   here, and every pointer reports non-collected, which leaves the generational
   heap (runtime.c) to own all memory. These mirror the signatures runtime.c and
   the emitted IR expect from collect.c. */
void cool_gc_anchor(void *sp) {
    (void)sp;
}
int cool_gc_is_collected(void *p) {
    (void)p;
    return 0;
}

#endif /* __wasm__ */
