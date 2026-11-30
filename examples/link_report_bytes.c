#include <stdint.h>

/* Calls a symbol whose name holds the byte 0xE9, which is not UTF-8 on its own.
   Nothing defines it, so the link fails, and the linker's report carries the
   byte as written. */
int64_t cafe(int64_t x) __asm__("caf\xe9");

int64_t c_calls_cafe(int64_t x) {
    return cafe(x);
}
