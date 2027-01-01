/*
 * -finstrument-functions: the program is linked though it has no functions
 * for it, and it runs as always. instrument_own.c has its own.
 */
#include <stdio.h>

static int __attribute__((noinline))
work(int n) {
    return n < 2 ? 1 : work(n - 1) + work(n - 2);
}

int
main(void) {
    int ok = work(15) == 987;

    printf("%s: a program with -finstrument-functions runs\n", ok ? "PASS" : "FAIL");
    return ok ? 0 : 20;
}
