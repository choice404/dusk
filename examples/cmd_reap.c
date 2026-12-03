/* The C side of cmd_reap.dusk: a wait that takes any child behind std.command's back,
   the way a C library that runs its own children does, and the subreaper switch
   that makes this process adopt its orphaned grandchildren. */

#include <stdint.h>
#include <sys/prctl.h>
#include <sys/types.h>
#include <sys/wait.h>

int64_t reap_fixture_wait_any(void) {
    int status = 0;
    return (int64_t)waitpid(-1, &status, 0);
}

int64_t reap_fixture_subreaper(void) {
    return (int64_t)prctl(PR_SET_CHILD_SUBREAPER, 1, 0, 0, 0);
}
