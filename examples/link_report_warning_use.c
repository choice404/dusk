#include <stdint.h>

/* References the symbol link_report_warning_def.c defines and warns about. */
int64_t cafe(int64_t x) __asm__("caf\xe9");

int64_t c_calls_cafe(int64_t x) {
    return cafe(x);
}
