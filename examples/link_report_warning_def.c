#include <stdint.h>

/* Defines a symbol whose name holds the byte 0xE9 and attaches a link warning to
   it, the way the C library warns about gets. Any object that references the
   symbol makes the linker print the warning, byte and all, on a link that
   succeeds. */
int64_t cafe(int64_t x) __asm__("caf\xe9");

int64_t cafe(int64_t x) {
    return x + 1;
}

__asm__(".pushsection \".gnu.warning.caf\xe9\"\n"
        ".string \"caf\xe9 is a test of the link report\"\n"
        ".popsection");
