/*
 * -fsanitize=undefined in C: the index of an array. A file of its own, for
 * GCC 6 uses "int [4]" as the name of int in all of a file with such an array.
 */
#include <stdint.h>

#include "capture.h"

struct pair {
    int first;
    int second[3];
};

static volatile int i, one = 1;
static volatile long long big;
static volatile signed char small;
static void *volatile pointer;
static int array[4];
static struct pair pairs[2];
static char memory[8];

static void *__attribute__((noinline))
make_array(int n) {
    int a[n];

    a[0] = 1;
    return &memory[a[0]];
}

static void
arrays(void) {
    char expected[200];

    i = 4;
    memset(pairs, 0, sizeof(pairs));
    REPORTS(small = (signed char) (pairs[0].second[i - 1] & 1), "index 3 out of bounds for type 'int [3]'\n");
    /* The object ends there too, which is a check and a report of its own */
    capture_begin();
    small = (signed char) (array[i] & 1);
    capture_end();
    sprintf(expected, ": runtime error: load of address 0x%0*lx with insufficient space for an object of type 'int'\n", sizeof(void *) == 8 ? 12 : 8, (unsigned long) (uintptr_t) &array[4]);
    check(strstr(captured, ": runtime error: index 4 out of bounds for type 'int [4]'\n") != NULL, "array[4]: the index");
    check(strstr(captured, expected) != NULL, "array[4]: the object");
    i = -1;
    REPORTS(small = (signed char) (pairs[1].second[i] & 1), "index -1 out of bounds for type 'int [3]'\n");
    big = 3;
    REPORTS(small = (signed char) (pairs[0].second[big] & 1), "index 3 out of bounds for type 'int [3]'\n");
    i = 3;
    SILENT(small = (signed char) (array[i] & 1));
    big = 2;
    SILENT(small = (signed char) (pairs[0].second[big] & 1));
    SILENT(pointer = make_array(one));
}

int
main(void) {
    arrays();
    return result();
}
