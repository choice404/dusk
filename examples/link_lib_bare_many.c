#include <stdint.h>

/* The host provides twenty five names, and the last call is a bare call of a dusk
   function, past the twenty errors lld prints before it stops. */
int64_t host_sym_00(int64_t x);
int64_t host_sym_01(int64_t x);
int64_t host_sym_02(int64_t x);
int64_t host_sym_03(int64_t x);
int64_t host_sym_04(int64_t x);
int64_t host_sym_05(int64_t x);
int64_t host_sym_06(int64_t x);
int64_t host_sym_07(int64_t x);
int64_t host_sym_08(int64_t x);
int64_t host_sym_09(int64_t x);
int64_t host_sym_10(int64_t x);
int64_t host_sym_11(int64_t x);
int64_t host_sym_12(int64_t x);
int64_t host_sym_13(int64_t x);
int64_t host_sym_14(int64_t x);
int64_t host_sym_15(int64_t x);
int64_t host_sym_16(int64_t x);
int64_t host_sym_17(int64_t x);
int64_t host_sym_18(int64_t x);
int64_t host_sym_19(int64_t x);
int64_t host_sym_20(int64_t x);
int64_t host_sym_21(int64_t x);
int64_t host_sym_22(int64_t x);
int64_t host_sym_23(int64_t x);
int64_t host_sym_24(int64_t x);
int64_t zhelper(int64_t x);

int64_t c_go(int64_t x) {
    int64_t sum = host_sym_00(x) + host_sym_01(x) + host_sym_02(x) + host_sym_03(x) + host_sym_04(x);
    sum += host_sym_05(x) + host_sym_06(x) + host_sym_07(x) + host_sym_08(x) + host_sym_09(x);
    sum += host_sym_10(x) + host_sym_11(x) + host_sym_12(x) + host_sym_13(x) + host_sym_14(x);
    sum += host_sym_15(x) + host_sym_16(x) + host_sym_17(x) + host_sym_18(x) + host_sym_19(x);
    sum += host_sym_20(x) + host_sym_21(x) + host_sym_22(x) + host_sym_23(x) + host_sym_24(x);
    return sum + zhelper(x);
}
