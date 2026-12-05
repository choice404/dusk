#define _GNU_SOURCE
/* fault.c: the home of the runtime's fault funnel, the one path every fault takes
   to end the process, and of the fault hook std.fault claims. The body is
   fault_impl.h, which this file compiles for native targets and wasm_shim.c for the
   wasm playground, where a fault writes its line and traps. This file adds the
   constructor.

   The constructor runs at priority 102, after signal.c's startup snapshot at 101 and
   before every runtime constructor at the default priority. It reads DUSK_FAULT once,
   where abort makes a fault end the process with SIGABRT and a core file rather than
   its class status, and registers the exit guard, which commits a normal exit before
   a late fault can print, and keeps a return from main from ending the process with
   another status while a fault is being handled. A library build has neither: its
   host owns the process, so a fault there aborts. */

#include "fault_impl.h"

#ifdef COOL_FAULT_HOOK
__attribute__((constructor(102))) static void cool_fault_init(void) {
    int saved = errno;
    cool_fault_startup();
    errno = saved;
}
#endif
