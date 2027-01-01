/*
 * -finstrument-functions with functions of the program's own: they are
 * called, not the empty ones of the library.
 */
#include <stdio.h>

#define HOOK __attribute__((no_instrument_function))

static int entered, left, failed;
static void *last;

extern void __cyg_profile_func_enter(void *function, void *call_site) HOOK;
extern void __cyg_profile_func_exit(void *function, void *call_site) HOOK;
static void check(int ok, const char *what) HOOK;
int main(void) HOOK;

void
__cyg_profile_func_enter(void *function, void *call_site) {
    (void) call_site;
    entered++;
    last = function;
}

void
__cyg_profile_func_exit(void *function, void *call_site) {
    (void) function;
    (void) call_site;
    left++;
}

static int __attribute__((noinline))
work(int n) {
    return n < 2 ? 1 : work(n - 1) + 1;
}

static void
check(int ok, const char *what) {
    printf("%s: %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok)
        failed = 20;
}

int
main(void) {
    int result;

    entered = left = 0; /* there may be constructors */
    result = work(5);
    check(result == 5, "the work is done");
    check(entered == 5, "each start is seen");
    check(left == 5, "each end is seen");
    check(last == (void *) work, "the function is named");
    return failed;
}
