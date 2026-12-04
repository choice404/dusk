#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

/* Runtime entries a program reaches here without std: the process exit std.process
   does not offer yet, the fault entry std.fault calls, for a program that cannot
   import std.fault since it defines a name std reserves, and the two the runtime
   keeps for its own parts, the formatted funnel and its fault actions. */
void cool_proc_exit(int64_t code);
void cool_std_fault(int64_t cls, const char *text, int64_t n);
void cool_fault(int cls, const char *loc, const char *fmt, ...);
int cool_fault_action_add(void (*fn)(void *), void *arg);

/* Ends the process with code through the runtime's exit path. */
void fault_fixture_exit(int64_t code) {
    cool_proc_exit(code);
}

/* Raises a Contract fault, class 13, whose text is x. */
void fault_fixture_raise(void) {
    cool_std_fault(13, "x", 1);
}

/* A fault action that faults itself, class 17, Internal. */
static void fault_fixture_bad_action(void *arg) {
    (void)arg;
    cool_fault(17, NULL, "the action faulted");
}

/* Registers the faulting action: 1 when it took a slot. */
int64_t fault_fixture_action(void) {
    return cool_fault_action_add(fault_fixture_bad_action, NULL) > 0 ? 1 : 0;
}

/* Points stdout at a pipe nothing reads and fills it, so a write to it would wait
   for good, with stdio fully buffered so a print waits in the buffer: the state a
   program piped into a reader that stopped is in. Answers 1 once the pipe is full. */
int64_t fault_fixture_fill_stdout(void) {
    static char block[4096];
    int p[2];
    if (pipe(p) != 0) {
        return 0;
    }
    setvbuf(stdout, NULL, _IOFBF, 4096);
    if (dup2(p[1], 1) < 0) {
        return 0;
    }
    close(p[1]);
    int flags = fcntl(1, F_GETFL);
    fcntl(1, F_SETFL, flags | O_NONBLOCK);
    memset(block, 'y', sizeof block);
    while (write(1, block, sizeof block) > 0) {
    }
    fcntl(1, F_SETFL, flags);
    return 1;
}
