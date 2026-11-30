#include <stdint.h>

/* The host application provides these three. run and quote share their names with
   std.os functions the library imports, which no C source can mean. */
int64_t host_ready(int64_t x);
int64_t run(int64_t x);
int64_t quote(int64_t x);

/* The C library's getuid, beside a dusk getuid in the library. */
int getuid(void);

int64_t c_go(int64_t x) {
    return host_ready(x) + run(x) + quote(x) + (int64_t)getuid();
}
