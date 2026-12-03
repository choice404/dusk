#include <stdint.h>

/* Two runtime entries a program reaches here without std: the process exit
   std.process does not offer yet, and the fault entry std.fault calls, for a program
   that cannot import std.fault since it defines a name std reserves. */
void cool_proc_exit(int64_t code);
void cool_std_fault(int64_t cls, const char *text, int64_t n);

/* Ends the process with code through the runtime's exit path. */
void fault_fixture_exit(int64_t code) {
    cool_proc_exit(code);
}

/* Raises a Contract fault, class 13, whose text is x. */
void fault_fixture_raise(void) {
    cool_std_fault(13, "x", 1);
}
