/*
 * -fsanitize=undefined,float-divide-by-zero,float-cast-overflow in C: each
 * check makes its report, word for word, and none when all is well.
 */
#include <errno.h>
#include <limits.h>
#include <stdint.h>

#include "capture.h"

struct pair {
    int first;
    int second[3];
};

static volatile int i, minus_one = -1, zero, one = 1, thirty_two = 32, top = INT_MAX, bottom = INT_MIN;
static volatile unsigned u;
static volatile long long big, big_top = LLONG_MAX, big_bottom = LLONG_MIN;
static volatile signed char small;
static volatile double d;
static volatile float f;
static volatile long double ld;
static int *volatile null_int;
static struct pair *volatile null_pair;
static void *volatile null_pointer;
static unsigned char memory[64] __attribute__((aligned(16)));
static char *volatile p;

static void __attribute__((noinline, nonnull(1, 2)))
no_null(const void *a, const void *b) {
    (void) a;
    (void) b;
}

/* The place is that of the function, so these are on one line each */
static void *__attribute__((noinline, returns_nonnull)) returns_null(void *x) { return x; }
enum { RETURNS_NULL_LINE = __LINE__ - 1 };

static const char *
text(const char *format, uintptr_t address) {
    static char buffer[1024];
    char printed[32];
    const char *at = strchr(format, '@');
    char *out = buffer;

    /* A '@' stands for the address, in the way the library prints it */
    if (sizeof(void *) == 8)
        sprintf(printed, "0x%012llx", (unsigned long long) address);
    else
        sprintf(printed, "0x%08lx", (unsigned long) address);
    while (at != NULL) {
        memcpy(out, format, at - format);
        out += at - format;
        strcpy(out, printed);
        out += strlen(out);
        format = at + 1;
        at = strchr(format, '@');
    }
    strcpy(out, format);
    return buffer;
}

static void
integers(void) {
    REPORTS(i = top + top, "signed integer overflow: 2147483647 + 2147483647 cannot be represented in type 'int'\n");
    REPORTS(i = bottom - one, "signed integer overflow: -2147483648 - 1 cannot be represented in type 'int'\n");
    REPORTS(i = top * top, "signed integer overflow: 2147483647 * 2147483647 cannot be represented in type 'int'\n");
    REPORTS(big = big_top + big_top, "signed integer overflow: 9223372036854775807 + 9223372036854775807 cannot be represented in type 'long long int'\n");
    REPORTS(big = big_bottom - one, "signed integer overflow: -9223372036854775808 - 1 cannot be represented in type 'long long int'\n");
    REPORTS(big = big_bottom * big_bottom, "signed integer overflow: -9223372036854775808 * -9223372036854775808 cannot be represented in type 'long long int'\n");
    REPORTS(i = -bottom, "negation of -2147483648 cannot be represented in type 'int'; cast to an unsigned type to negate this value to itself\n");
    REPORTS(big = -big_bottom, "negation of -9223372036854775808 cannot be represented in type 'long long int'; cast to an unsigned type to negate this value to itself\n");
    REPORTS(i = bottom / minus_one, "division of -2147483648 by -1 cannot be represented in type 'int'\n");
    REPORTS(big = big_bottom / minus_one, "division of -9223372036854775808 by -1 cannot be represented in type 'long long int'\n");
    SILENT(i = top - one);
    SILENT(i = bottom + one);
    SILENT(i = minus_one * top);
    SILENT(big = big_top + minus_one);
    SILENT(i = -top);
    SILENT(i = bottom / one);
    SILENT(u = UINT_MAX; u++);
}

static void
shifts(void) {
    REPORTS(i = one << thirty_two, "shift exponent 32 is too large for 32-bit type 'int'\n");
    REPORTS(i = one << minus_one, "shift exponent -1 is negative\n");
    REPORTS(i = one >> minus_one, "shift exponent -1 is negative\n");
    REPORTS(i = minus_one << one, "left shift of negative value -1\n");
    REPORTS(i = top << one, "left shift of 2147483647 by 1 places cannot be represented in type 'int'\n");
    REPORTS(u = (unsigned) one << thirty_two, "shift exponent 32 is too large for 32-bit type 'unsigned int'\n");
    REPORTS(big = (long long) one << (thirty_two + thirty_two), "shift exponent 64 is too large for 64-bit type 'long long int'\n");
    REPORTS(big = (long long) one >> big_top, "shift exponent 9223372036854775807 is too large for 64-bit type 'long long int'\n");
    SILENT(i = one << (thirty_two - 2));
    SILENT(u = (unsigned) one << (thirty_two - 1));
    SILENT(i = minus_one >> (thirty_two - 1));
    SILENT(big = (long long) one << thirty_two);
}

static void
floats(void) {
    d = 1e30;
    REPORTS(i = (int) d, "1e+30 is outside the range of representable values of type 'int'\n");
    f = -1e20f;
    REPORTS(i = (int) f, "-1e+20 is outside the range of representable values of type 'int'\n");
    ld = 3e300L;
    REPORTS(big = (long long) ld, "3e+300 is outside the range of representable values of type 'long long int'\n");
    d = -129.5;
    REPORTS(small = (signed char) d, "-129.5 is outside the range of representable values of type 'signed char'\n");
    d = 4294967296.0;
    REPORTS(u = (unsigned) d, "4.29497e+09 is outside the range of representable values of type 'unsigned int'\n");
    d = __builtin_nan("");
    REPORTS(i = (int) d, "nan is outside the range of representable values of type 'int'\n");
    d = __builtin_inf();
    REPORTS(i = (int) d, "inf is outside the range of representable values of type 'int'\n");
    REPORTS(d = d / zero, "division by zero\n");
    f = 1;
    REPORTS(f = f / (float) zero, "division by zero\n");
    d = 2147483647.0;
    SILENT(i = (int) d);
    d = -128.5;
    SILENT(small = (signed char) d);
    SILENT(d = d / one);
}

static void
pointers(void) {
    static const char shown[] =
        "@: note: pointer points here\n"
        " 82 83 84 85 86 87  88 89 8a 8b 8c 8d 8e 8f  90 91 92 93 94 95 96 97  98 99 9a 9b 9c 9d 9e 9f  a0 a1\n"
        "             ^ \n";
    char expected[1024];
    _Bool truth;
    _Bool *volatile q = &truth;
    volatile size_t offset;
    int k;

    for (k = 0; k < (int) sizeof(memory); k++)
        memory[k] = (unsigned char) (k + 128);
    p = (char *) memory + 6;

    sprintf(expected, "load of misaligned address @ for type 'volatile int', which requires 4 byte alignment\n%s", shown);
    REPORTS(i = *(volatile int *) p, text(expected, (uintptr_t) p));
    sprintf(expected, "member access within misaligned address @ for type 'struct pair', which requires 4 byte alignment\n%s", shown);
    REPORTS(i = ((struct pair *) p)->first, text(expected, (uintptr_t) p));
#if __GNUC__ >= 8 /* before, an address is not checked */
    REPORTS(null_int = &null_pair->first, "member access within null pointer of type 'struct pair'\n");
#endif
    null_int = NULL;
    p = (char *) memory + 8;
    SILENT(i = *(volatile int *) p);
    SILENT(i = ((struct pair *) p)->second[2]);

    /* A store: what is seen is the memory before it */
    p = (char *) memory + 6;
    sprintf(expected, "store to misaligned address @ for type 'volatile int', which requires 4 byte alignment\n%s", shown);
    REPORTS(*(volatile int *) p = 0, text(expected, (uintptr_t) p));

    memset(&truth, 7, 1);
#if __GNUC__ < 8
    (void) q; /* not checked if it is volatile */
#elif __GNUC__ >= 16
    REPORTS(i = *q, "load of value 7, which is not a valid value for type 'bool'\n");
#else
    REPORTS(i = *q, "load of value 7, which is not a valid value for type '_Bool'\n");
#endif
    truth = 1;
    SILENT(i = *q);

#if __GNUC__ >= 8
    p = (char *) 0 - 16;
    offset = 32;
    REPORTS(p = p + offset, text(sizeof(size_t) == 8 ? "pointer index expression with base @ overflowed to 0x000000000010\n" :
            "pointer index expression with base @ overflowed to 0x00000010\n", (uintptr_t) 0 - 16));
    p = (char *) memory;
    SILENT(p = p + 5);
#endif
}

static void
arguments(void) {
    null_pointer = NULL;
    REPORTS(no_null(memory, null_pointer), "null pointer passed as argument 2, which is declared to never be null\n");
    REPORTS(no_null(null_pointer, memory), "null pointer passed as argument 1, which is declared to never be null\n");
    SILENT(no_null(memory, memory));

    capture_begin();
    returns_null(memory);
    expect_nothing("returns_null(memory) is silent");
    capture_begin();
    returns_null(null_pointer);
    expect_report(__FILE__, RETURNS_NULL_LINE, "returns_null(null_pointer)", "null pointer returned from function declared to never return null\n");

#if __GNUC__ >= 8
    REPORTS(i = __builtin_clz((unsigned) zero), "passing zero to __builtin_clz(), which is not a valid argument\n");
    REPORTS(i = __builtin_ctzll((unsigned long long) zero), "passing zero to __builtin_ctz(), which is not a valid argument\n");
    SILENT(i = __builtin_clz((unsigned) one));
#endif
}

/* One report for a place, whatever comes there, and errno is left alone */
static void
repeated(void) {
    int k;

    capture_begin();
    errno = 77;
    for (k = 0; k < 1000; k++) i = bottom - (k + 1);
    expect_report(__FILE__, __LINE__ - 1, "a loop reports once", "signed integer overflow: -2147483648 - 1 cannot be represented in type 'int'\n");
    check(errno == 77, "errno is as it was");
}

int
main(void) {
    integers();
    shifts();
    floats();
    pointers();
    arguments();
    repeated();
    return result();
}
