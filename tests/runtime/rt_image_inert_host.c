/* The host half of the inert image guard check: a plain executable that calls into
   the shared object holding the runtime. */

#include <stdio.h>

int rt_inert_release(void);

int main(void) {
    printf("released %d\n", rt_inert_release());
    return 0;
}
