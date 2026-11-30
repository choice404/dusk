#include <stdint.h>

/* Calls a dusk function by its bare name and also defines a second main, two link
   errors at once. */
int64_t dusk_bump(int64_t x);

int64_t c_bump(int64_t x) {
    return dusk_bump(x);
}

int main(void) {
    return 0;
}
