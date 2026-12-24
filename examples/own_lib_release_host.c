/* A C host that calls own_lib_churn in libown_lib_release.a and prints how many
   blocks one call left live, 0 when the library was built with the releases. */
#include <stdio.h>
#include "own_lib_release.h"

int main(void) {
    printf("left live: %lld\n", (long long)own_lib_churn(3));
    return 0;
}
