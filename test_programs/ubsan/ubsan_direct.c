/*
 * The functions of libubsan, called with data made by hand: also those that
 * only an older or a newer GCC than this one uses, the ones with _abort, the
 * options, and many threads at once. Not built with -fsanitize.
 *
 * The program starts itself for what ends a program.
 */
#include <errno.h>
#include <malloc.h>
#include <pthread.h>
#include <stdint.h>

#include "capture.h"

struct location {
    const char *file;
    uint32_t line;
    uint32_t column;
};

struct type {
    uint16_t kind;
    uint16_t info;
    char name[28];
};

struct typed {
    struct location at;
    const struct type *type;
};

struct two_types {
    struct location at;
    const struct type *first;
    const struct type *second;
};

struct mismatch {
    struct location at;
    const struct type *type;
    unsigned long alignment;
    unsigned char kind;
};

struct mismatch_v1 {
    struct location at;
    const struct type *type;
    unsigned char log_alignment;
    unsigned char kind;
};

struct nonnull {
    struct location at;
    struct location attribute;
    int argument;
};

struct builtin {
    struct location at;
    unsigned char kind;
};

#define DECLARE(name, parameters)                 \
    extern void __ubsan_handle_##name parameters; \
    extern void __ubsan_handle_##name##_abort parameters;

DECLARE(type_mismatch, (struct mismatch *, uintptr_t))
DECLARE(type_mismatch_v1, (struct mismatch_v1 *, uintptr_t))
DECLARE(add_overflow, (struct typed *, uintptr_t, uintptr_t))
DECLARE(sub_overflow, (struct typed *, uintptr_t, uintptr_t))
DECLARE(mul_overflow, (struct typed *, uintptr_t, uintptr_t))
DECLARE(negate_overflow, (struct typed *, uintptr_t))
DECLARE(divrem_overflow, (struct typed *, uintptr_t, uintptr_t))
DECLARE(load_invalid_value, (struct typed *, uintptr_t))
DECLARE(vla_bound_not_positive, (struct typed *, uintptr_t))
DECLARE(shift_out_of_bounds, (struct two_types *, uintptr_t, uintptr_t))
DECLARE(out_of_bounds, (struct two_types *, uintptr_t))
DECLARE(float_cast_overflow, (struct two_types *, uintptr_t))
DECLARE(nonnull_arg, (struct nonnull *))
DECLARE(nonnull_return, (struct nonnull *))
DECLARE(nonnull_return_v1, (struct location *, struct location *))
DECLARE(pointer_overflow, (struct location *, uintptr_t, uintptr_t))
DECLARE(invalid_builtin, (struct builtin *))
extern void __ubsan_handle_builtin_unreachable(struct location *);
extern void __ubsan_handle_missing_return(struct location *);

static const struct type t_s8 = {0, 3 << 1 | 1, "'signed char'"}, t_u8 = {0, 3 << 1, "'unsigned char'"};
static const struct type t_s16 = {0, 4 << 1 | 1, "'short int'"}, t_u16 = {0, 4 << 1, "'short unsigned int'"};
static const struct type t_s32 = {0, 5 << 1 | 1, "'int'"}, t_u32 = {0, 5 << 1, "'unsigned int'"};
static const struct type t_s64 = {0, 6 << 1 | 1, "'long long int'"}, t_u64 = {0, 6 << 1, "'long long unsigned int'"};
static const struct type t_s128 = {0, 7 << 1 | 1, "'__int128'"}, t_u128 = {0, 7 << 1, "'__int128 unsigned'"};
static const struct type t_float = {1, 32, "'float'"}, t_double = {1, 64, "'double'"};
static const struct type t_long = {1, 8 * sizeof(long double), "'long double'"};
static const struct type t_other = {0xffff, 0, "'struct thing'"}, t_half = {1, 16, "'_Float16'"}, t_wide = {0, 8 << 1 | 1, "'wide'"};

/* A value of 64 bits goes as it is if an address has as many, else its address */
static uintptr_t
wide(uint64_t value) {
    static uint64_t kept[4];
    static int next;

    if (sizeof(uintptr_t) == 8)
        return (uintptr_t) value;
    next = (next + 1) % 4;
    kept[next] = value;
    return (uintptr_t) &kept[next];
}

static uintptr_t
number128(uint64_t high, uint64_t low) {
    static uint64_t kept[4][2];
    static int next;
    const uint16_t one = 1;
    int little = *(const unsigned char *) &one;

    next = (next + 1) % 4;
    kept[next][little] = high;
    kept[next][!little] = low;
    return (uintptr_t) kept[next];
}

static uintptr_t
number_float(float value) {
    uint32_t bits;

    memcpy(&bits, &value, 4);
    return bits;
}

static uintptr_t
number_double(double value) {
    uint64_t bits;

    memcpy(&bits, &value, 8);
    return wide(bits);
}

static const unsigned char memory[64] __attribute__((aligned(16))) = {
    0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88, 0x99, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20
};
#define MEMORY ((uintptr_t) memory)
#define SHOWN_AT_9                                                                                          \
    "@: note: pointer points here\n"                                                                        \
    " 55 66 77  88 99 aa bb cc dd ee ff  01 02 03 04 05 06 07 08  09 0a 0b 0c 0d 0e 0f 10  11 12 13 14 00\n" \
    "              ^ \n"
#define SHOWN_AT_8                                                                                          \
    "@: note: pointer points here\n"                                                                        \
    " 44 55 66 77  88 99 aa bb cc dd ee ff  01 02 03 04 05 06 07 08  09 0a 0b 0c 0d 0e 0f 10  11 12 13 14\n" \
    "              ^ \n"

/* Any function, with or without _abort, in a new place each time */
#define CALL(name, arguments) (fatal ? (__ubsan_handle_##name##_abort arguments) : (__ubsan_handle_##name arguments))

#define CASE(expected_text, ...)   \
    if (number == count++) {           \
        *expected = expected_text;     \
        if (run) {                     \
            __VA_ARGS__;               \
        }                              \
        return 1;                      \
    }

#define TYPED(name, type_, ...)                                        \
    do {                                                               \
        static struct typed data = {{"some/file.c", 12, 34}, &(type_)}; \
        CALL(name, (&data, __VA_ARGS__));                              \
    } while (0)

#define TWO(name, type1, type2, ...)                                                 \
    do {                                                                             \
        static struct two_types data = {{"some/file.c", 12, 34}, &(type1), &(type2)}; \
        CALL(name, (&data, __VA_ARGS__));                                            \
    } while (0)

#define OLD_ACCESS(type_, alignment_, kind_, pointer)                                            \
    do {                                                                                         \
        static struct mismatch data = {{"some/file.c", 12, 34}, &(type_), (alignment_), (kind_)}; \
        CALL(type_mismatch, (&data, (pointer)));                                                 \
    } while (0)

#define ACCESS(type_, log_, kind_, pointer)                                                    \
    do {                                                                                       \
        static struct mismatch_v1 data = {{"some/file.c", 12, 34}, &(type_), (log_), (kind_)}; \
        CALL(type_mismatch_v1, (&data, (pointer)));                                            \
    } while (0)

#define POINTERS(base, result)                                    \
    do {                                                          \
        static struct location at = {"some/file.c", 12, 34};      \
        CALL(pointer_overflow, (&at, (uintptr_t) (base), (uintptr_t) (result))); \
    } while (0)

#define BUILTIN(kind_)                                              \
    do {                                                            \
        static struct builtin data = {{"some/file.c", 12, 34}, kind_}; \
        CALL(invalid_builtin, (&data));                             \
    } while (0)

#define TOP_BIT ((uintptr_t) 1 << (8 * sizeof(uintptr_t) - 1))

/* Case NUMBER: what it has to print after the place, '@' is the address MEMORY + *SHIFT; returns 0 after the last */
static int
test_case(int number, int run, int fatal, const char **expected) {
    int count = 0;

    /* Each function that has two forms, at least once */
    CASE("signed integer overflow: 1 + -2 cannot be represented in type 'int'\n", TYPED(add_overflow, t_s32, 1, (uint32_t) -2));
    CASE("unsigned integer overflow: 4294967295 + 2 cannot be represented in type 'unsigned int'\n", TYPED(add_overflow, t_u32, 0xffffffff, 2));
    CASE("signed integer overflow: -9223372036854775808 - 9223372036854775807 cannot be represented in type 'long long int'\n", TYPED(sub_overflow, t_s64, wide((uint64_t) 1 << 63), wide(~(uint64_t) 0 >> 1)));
    CASE("unsigned integer overflow: 0 * 18446744073709551615 cannot be represented in type 'long long unsigned int'\n", TYPED(mul_overflow, t_u64, wide(0), wide(~(uint64_t) 0)));
    CASE("negation of -128 cannot be represented in type 'signed char'; cast to an unsigned type to negate this value to itself\n", TYPED(negate_overflow, t_s8, 0x80));
    CASE("negation of 128 cannot be represented in type 'unsigned char'\n", TYPED(negate_overflow, t_u8, 0x80));
    CASE("division of -32768 by -1 cannot be represented in type 'short int'\n", TYPED(divrem_overflow, t_s16, 0x8000, 0xffff));
    CASE("division by zero\n", TYPED(divrem_overflow, t_s32, 5, 0));
    CASE("division by zero\n", TYPED(divrem_overflow, t_u16, 0xffff, 0));
    CASE("division by zero\n", TYPED(divrem_overflow, t_u64, wide(5), wide(~(uint64_t) 0))); /* not -1; no compiler asks */
    CASE("division by zero\n", TYPED(divrem_overflow, t_u128, number128(0, 5), number128(~(uint64_t) 0, ~(uint64_t) 0)));
    CASE("division by zero\n", TYPED(divrem_overflow, t_double, number_double(1), number_double(0)));
    CASE("load of value 255, which is not a valid value for type 'unsigned char'\n", TYPED(load_invalid_value, t_u8, 0xff));
    CASE("variable length array bound evaluates to non-positive value -7\n", TYPED(vla_bound_not_positive, t_s32, (uint32_t) -7));
    CASE("variable length array bound evaluates to non-positive value 0\n", TYPED(vla_bound_not_positive, t_u32, 0));

    CASE("shift exponent -1 is negative\n", TWO(shift_out_of_bounds, t_s32, t_s32, 1, (uint32_t) -1));
    CASE("shift exponent 32 is too large for 32-bit type 'int'\n", TWO(shift_out_of_bounds, t_s32, t_s32, 1, 32));
    CASE("shift exponent 64 is too large for 64-bit type 'long long unsigned int'\n", TWO(shift_out_of_bounds, t_u64, t_u8, wide(1), 64));
    CASE("shift exponent 0x00000000000000010000000000000000 is too large for 32-bit type 'int'\n", TWO(shift_out_of_bounds, t_s32, t_u128, 1, number128(1, 0)));
    CASE("left shift of negative value -3\n", TWO(shift_out_of_bounds, t_s32, t_s32, (uint32_t) -3, 31));
    CASE("left shift of 2 by 31 places cannot be represented in type 'int'\n", TWO(shift_out_of_bounds, t_s32, t_u64, 2, wide(31)));
    CASE("index -1 out of bounds for type 'struct thing'\n", TWO(out_of_bounds, t_other, t_s32, (uint32_t) -1));
    CASE("index 65535 out of bounds for type 'struct thing'\n", TWO(out_of_bounds, t_other, t_u16, 0xffff));
    CASE("-1e+20 is outside the range of representable values of type 'int'\n", TWO(float_cast_overflow, t_float, t_s32, number_float(-1e20f)));
    CASE("1.5e-07 is outside the range of representable values of type 'int'\n", TWO(float_cast_overflow, t_double, t_s32, number_double(1.5e-7)));

    CASE("null pointer passed as argument 3, which is declared to never be null\n",
         static struct nonnull data = {{"some/file.c", 12, 34}, {NULL, 0, 0}, 3}; CALL(nonnull_arg, (&data)));
    CASE("null pointer passed as argument 12, which is declared to never be null\nhere.h:5:6: note: nonnull attribute specified here\n",
         static struct nonnull data = {{"some/file.c", 12, 34}, {"here.h", 5, 6}, 12}; CALL(nonnull_arg, (&data)));
    CASE("null pointer returned from function declared to never return null\n",
         static struct nonnull data = {{"some/file.c", 12, 34}, {NULL, 0, 0}, 0}; CALL(nonnull_return, (&data)));
    CASE("null pointer returned from function declared to never return null\nhere.h:5: note: returns_nonnull attribute specified here\n",
         static struct location at = {"some/file.c", 12, 34}; static struct location attribute = {"here.h", 5, 0}; CALL(nonnull_return_v1, (&attribute, &at)));

    CASE("applying zero offset to null pointer\n", POINTERS(0, 0));
    CASE("applying non-zero offset 4096 to null pointer\n", POINTERS(0, 4096));
    CASE("applying non-zero offset to non-null pointer @ produced null pointer\n", POINTERS(MEMORY + 8, 0));
    CASE("pointer index expression with base @ overflowed to ~\n", POINTERS(MEMORY + 8, MEMORY ^ TOP_BIT));
    CASE("addition of unsigned offset to @ overflowed to !\n", POINTERS(MEMORY + 8, MEMORY));
    CASE("subtraction of unsigned offset from ! overflowed to @\n", POINTERS(MEMORY, MEMORY + 8));
    CASE("passing zero to __builtin_ctz(), which is not a valid argument\n", BUILTIN(0));
    CASE("passing zero to __builtin_clz(), which is not a valid argument\n", BUILTIN(1));

    /* All kinds of access, in both forms of the data */
    CASE("load of null pointer of type 'int'\n", ACCESS(t_s32, 2, 0, 0));
    CASE("store to misaligned address # for type 'int', which requires 4 byte alignment\n" SHOWN_AT_9, ACCESS(t_s32, 2, 1, MEMORY + 9));
    CASE("reference binding to misaligned address @ for type 'int', which requires 16 byte alignment\n" SHOWN_AT_8, ACCESS(t_s32, 4, 2, MEMORY + 8));
    CASE("member access within address @ with insufficient space for an object of type 'int'\n" SHOWN_AT_8, ACCESS(t_s32, 3, 3, MEMORY + 8));
    CASE("member call on null pointer of type 'int'\n", ACCESS(t_s32, 0, 4, 0));
    CASE("constructor call on null pointer of type 'int'\n", ACCESS(t_s32, 0, 5, 0));
    CASE("downcast of null pointer of type 'int'\n", ACCESS(t_s32, 0, 6, 0));
    CASE("downcast of null pointer of type 'int'\n", ACCESS(t_s32, 0, 7, 0));
    CASE("upcast of null pointer of type 'int'\n", ACCESS(t_s32, 0, 8, 0));
    CASE("cast to virtual base of null pointer of type 'int'\n", ACCESS(t_s32, 0, 9, 0));
    CASE("access to null pointer of type 'int'\n", ACCESS(t_s32, 0, 10, 0));
    CASE("load of null pointer of type 'int'\n", OLD_ACCESS(t_s32, 4, 0, 0));
    CASE("store to misaligned address # for type 'int', which requires 4 byte alignment\n" SHOWN_AT_9, OLD_ACCESS(t_s32, 4, 1, MEMORY + 9));
    CASE("load of address @ with insufficient space for an object of type 'int'\n" SHOWN_AT_8, OLD_ACCESS(t_s32, 0, 0, MEMORY + 8));
    CASE("member access within address @ with insufficient space for an object of type 'int'\n" SHOWN_AT_8, OLD_ACCESS(t_s32, 8, 3, MEMORY + 8));

    if (fatal) { /* numbers below need no second form */
        CASE("execution reached an unreachable program point\n", static struct location at = {"some/file.c", 12, 34}; __ubsan_handle_builtin_unreachable(&at));
        CASE("execution reached the end of a value-returning function without returning a value\n", static struct location at = {"some/file.c", 12, 34}; __ubsan_handle_missing_return(&at));
        return 0;
    }

#define VALUE(type, value, printed) CASE("load of value " printed ", which is not a valid value for type 'x'\n", show(&(type), value))
    {
        static struct typed data;
        static struct type copy;
#define show(type_, value) (copy = *(type_), strcpy(copy.name, "'x'"), data.type = &copy, data.at.file = "some/file.c", data.at.line = 12, data.at.column = 34, __ubsan_handle_load_invalid_value(&data, value))

        VALUE(t_s8, 0x7f, "127");
        VALUE(t_s8, (uintptr_t) -1, "-1");
        VALUE(t_s8, 0xffffff01u, "1");
        VALUE(t_u8, 0xffffffffu, "255");
        VALUE(t_s16, 0x7fff, "32767");
        VALUE(t_s16, 0xffff8001u, "-32767");
        VALUE(t_u16, 0xabcd1234u, "4660");
        VALUE(t_s32, 0x7fffffff, "2147483647");
        VALUE(t_u32, 0x80000000u, "2147483648");
        VALUE(t_s64, wide(0x100000000ull), "4294967296");
        VALUE(t_s64, wide(0xffffffff00000000ull), "-4294967296");
        VALUE(t_u64, wide(0x8000000000000000ull), "9223372036854775808");
        VALUE(t_s128, number128(0, 10), "10");
        VALUE(t_s128, number128(~0ull, ~0ull), "-1");
        VALUE(t_s128, number128(~0ull, 1ull << 63), "-9223372036854775808");
        VALUE(t_s128, number128(~0ull, 1), "0xffffffffffffffff0000000000000001");
        VALUE(t_s128, number128(0, 1ull << 63), "0x00000000000000008000000000000000");
        VALUE(t_u128, number128(0, 1ull << 63), "9223372036854775808");
        VALUE(t_u128, number128(0xfedcba9876543210ull, 1), "0xfedcba98765432100000000000000001");
        VALUE(t_float, number_float(0.1f), "0.1");
        VALUE(t_float, number_float(3.4028235e38f), "3.40282e+38");
        VALUE(t_double, number_double(1.7976931348623157e308), "1.79769e+308");
        VALUE(t_double, number_double(4.9406564584124654e-324), "4.94066e-324");
        VALUE(t_double, number_double(-0.0), "-0");
        VALUE(t_double, number_double(-__builtin_inf()), "-inf");
        VALUE(t_double, number_double(999999.5), "1e+06");
        VALUE(t_double, number_double(999998.5), "999998");
        VALUE(t_double, number_double(999999.0), "999999");
        VALUE(t_double, number_double(123456.0), "123456");
        VALUE(t_double, number_double(1234567.0), "1.23457e+06");
        VALUE(t_double, number_double(0.0001), "0.0001");
        VALUE(t_double, number_double(0.00001), "1e-05");
        VALUE(t_double, number_double(1.5), "1.5");
        VALUE(t_double, number_double(1000), "1000");
        VALUE(t_half, 0, "<unknown>");
        VALUE(t_wide, 0, "<unknown>");
        VALUE(t_other, 0, "<unknown>");
    }
    CASE("load of value 2.5, which is not a valid value for type 'long double'\n", static long double value = 2.5L; TYPED(load_invalid_value, t_long, (uintptr_t) &value));

    return 0;
}

/* '@' is the address MEMORY + 8, '#' + 9, '!' + 0, '~' + 0 with the top bit turned */
static const char *
complete(const char *format) {
    static char buffer[1024];
    char *out = buffer;

    strcpy(out, "some/file.c:12:34: runtime error: ");
    out += strlen(out);
    for (; *format != '\0'; format++) {
        uintptr_t address = *format == '@' ? MEMORY + 8 : *format == '#' ? MEMORY + 9 : *format == '!' ? MEMORY : *format == '~' ? MEMORY ^ TOP_BIT : 0;

        if (address == 0)
            *out++ = *format;
        else
            out += sprintf(out, sizeof(uintptr_t) == 8 ? "0x%012lx" : "0x%08lx", (unsigned long) address);
    }
    *out = '\0';
    return buffer;
}

/* In the text of SHOWN_AT_9 the address is that of the access */
static const char *
fix_address(const char *format) {
    static char copy[1024];
    char *p;

    strcpy(copy, format);
    if (strchr(copy, '#') != NULL)
        for (p = copy; *p != '\0'; p++)
            if (*p == '@')
                *p = '#';
    return copy;
}

/****************************************************************************/

#define CHILD_FILE "ubsan_child.tmp"

/* Runs this program with the arguments; what it reports is in CAPTURED then */
static int
run_child(const char *self, const char *arguments) {
    char command[1024];
    int status;

    fflush(stdout);
    sprintf(command, "%s %s", self, arguments);
    status = system(command);
#ifndef __amigaos4__
    status = status >> 8 & 255;
#endif
    read_captured(CHILD_FILE);
    remove(CHILD_FILE);
    return status;
}

static void
child_output(void) {
    int fd = open(CHILD_FILE, O_RDWR | O_CREAT | O_TRUNC, 0644);

    dup2(fd, 2);
}

static struct typed child_data[2] = {{{"first.c", 1, 2}, &t_s32}, {{"second.c", 3, 4}, &t_s32}};
#define FIRST_REPORT "first.c:1:2: runtime error: signed integer overflow: 1 + 2 cannot be represented in type 'int'\n"
#define SECOND_REPORT "second.c:3:4: runtime error: signed integer overflow: 3 + 4 cannot be represented in type 'int'\n"

static int __attribute__((noinline))
child(int argc, char **argv) {
    char where[40];
    const char *expected;

    child_output();
    if (strcmp(argv[1], "abort") == 0) {
        test_case(atoi(argv[2]), 1, 1, &expected);
        return 99;
    }

    /* A fatal report is made again, though the place is known: without the column, which is the mark of that */
    if (strcmp(argv[1], "again") == 0) {
        __ubsan_handle_add_overflow(&child_data[0], 1, 2);
        __ubsan_handle_add_overflow(&child_data[0], 1, 2);
        __ubsan_handle_add_overflow_abort(&child_data[0], 1, 2);
        return 99;
    }

    /* The options are read at the first report */
    if (argc > 2)
        setenv("UBSAN_OPTIONS", argv[2], 1);
    else
        unsetenv("UBSAN_OPTIONS");
    __ubsan_handle_add_overflow(&child_data[0], 1, 2);
    __ubsan_handle_add_overflow(&child_data[1], 3, 4);
    sprintf(where, "child %lx\n", (unsigned long) (uintptr_t) child);
    write(2, where, strlen(where));
    return 42;
}

static void
check_option(const char *self, const char *options, int status, const char *expected) {
    char arguments[200], what[300];
    int got;

    sprintf(arguments, options != NULL ? "options \"%s\"" : "options", options);
    got = run_child(self, arguments);
    if (strstr(captured, "child ") != NULL)
        *strstr(captured, "child ") = '\0';
    sprintf(what, "UBSAN_OPTIONS=%s: ends with %d", options != NULL ? options : "(none)", status);
    check(got == status && strcmp(captured, expected) == 0, what);
    if (got != status || strcmp(captured, expected) != 0)
        printf("  got %d and: %s\n", got, captured);
}

static void
options(const char *self) {
    const char *p;
    unsigned long first = 0, caller = 0;
    int frames = 0;

    check_option(self, NULL, 42, FIRST_REPORT SECOND_REPORT);
    check_option(self, "", 42, FIRST_REPORT SECOND_REPORT);
    check_option(self, "halt_on_error=1", 1, FIRST_REPORT);
    check_option(self, "halt_on_error=yes:exitcode=7", 7, FIRST_REPORT);
    check_option(self, "exitcode=15,halt_on_error=true", 15, FIRST_REPORT);
    check_option(self, "halt_on_error=1:halt_on_error=0", 42, FIRST_REPORT SECOND_REPORT);
    check_option(self, "halt_on_error=no:exitcode=7", 42, FIRST_REPORT SECOND_REPORT);
    check_option(self, "halt_on_errors=1:alt_on_error=1:x:halt_on_error", 42, FIRST_REPORT SECOND_REPORT);
    check_option(self, "halt_on_error=maybe", 42, FIRST_REPORT SECOND_REPORT);
    check_option(self, "other=halt:x halt_on_error=1 exitcode=-3", 1, FIRST_REPORT);
    check_option(self, "exitcode=5:exitcode=4294967302:halt_on_error=1", 5, FIRST_REPORT);
    check_option(self, "print_stacktrace=0", 42, FIRST_REPORT SECOND_REPORT);

    /* Lines "    #N ..." after each of the two reports, then an empty one */
    check(run_child(self, "options print_stacktrace=1") == 42, "print_stacktrace=1 does not end the program");
    check(strncmp(captured, FIRST_REPORT "    #0 ", strlen(FIRST_REPORT "    #0 ")) == 0, "print_stacktrace=1: the calls follow the report");
    p = captured + strlen(FIRST_REPORT);
    while (strncmp(p, "    #", 5) == 0 && atoi(p + 5) == frames && (p = strchr(p, '\n')) != NULL) {
        frames++;
        p++;
    }
    check(frames >= 2, "print_stacktrace=1: there are several, numbered from 0");
    check(p != NULL && strncmp(p, "\n" SECOND_REPORT "    #0 ", strlen("\n" SECOND_REPORT "    #0 ")) == 0, "print_stacktrace=1: an empty line, then the next report");
    /* The last 0x of the first line is the address, with each form of the text */
    p = captured + strlen(FIRST_REPORT);
    for (; *p != '\0' && *p != '\n'; p++)
        if (strncmp(p, "0x", 2) == 0 && (first == 0 || p[-1] == '['))
            first = strtoul(p, NULL, 16);
    if (strstr(captured, "\nchild ") != NULL)
        caller = strtoul(strstr(captured, "\nchild ") + 7, NULL, 16);
    check(caller != 0 && first - caller < 4096, "print_stacktrace=1: the first is the function with the error");
    check(strstr(captured, " 0x0 ") == NULL && strstr(captured, " 0x0\n") == NULL && strstr(captured, "(nil)") == NULL, "print_stacktrace=1: no empty addresses");
    printf("%s", captured);
}

/****************************************************************************/

#define THREADS 8
#define PLACES 20
/* Longer than what is written at once */
#define LONG_NAME "a/long/name/a/long/name/a/long/name/a/long/name/a/long/name/a/long/name/a/long/name/a/long/name/a/long/name/a/long/name/a/long/name/a/long/name/a/long/name/a/long/name/a/long/name/a/long/name/a/long/name/a/long/name/a/long/name/a/long/name/a/long/name/a/long/name/thread.c"

static struct typed shared = {{"shared.c", 1, 1}, &t_s32};
static struct typed places[THREADS][PLACES];
static volatile int ready;

static void *
reporter(void *arg) {
    int self = (int) (intptr_t) arg, k;

    __sync_fetch_and_add(&ready, 1);
    while (ready < THREADS)
        usleep(1000);
    for (k = 0; k < PLACES; k++) {
        __ubsan_handle_mul_overflow(&shared, 5, 6);
        __ubsan_handle_sub_overflow(&places[self][k], (uintptr_t) self, (uintptr_t) k);
    }
    return NULL;
}

static void
threads(void) {
    static char seen[THREADS][PLACES];
    pthread_t thread[THREADS];
    int k, n, shared_count = 0, bad = 0, missing = 0;
    char *line, *next;

    for (n = 0; n < THREADS; n++) {
        for (k = 0; k < PLACES; k++) {
            struct typed data = {{LONG_NAME, 0, 7}, &t_s32};

            data.at.line = (uint32_t) (1000 * (n + 1) + k);
            places[n][k] = data;
        }
    }

    capture_begin();
    for (n = 0; n < THREADS; n++)
        pthread_create(&thread[n], NULL, reporter, (void *) (intptr_t) n);
    for (n = 0; n < THREADS; n++)
        pthread_join(thread[n], NULL);
    capture_end();

    for (line = captured; *line != '\0'; line = next) {
        char whole[600];
        const int prefix = (int) strlen(LONG_NAME ":");

        next = strchr(line, '\n');
        next = next != NULL ? next + 1 : line + strlen(line);
        if (strncmp(line, "shared.c:1:1: runtime error: signed integer overflow: 5 * 6 cannot be represented in type 'int'\n", next - line) == 0) {
            shared_count++;
            continue;
        }
        n = -1;
        k = -1;
        if (strncmp(line, LONG_NAME ":", prefix) == 0) {
            n = atoi(line + prefix) / 1000 - 1;
            k = atoi(line + prefix) % 1000;
        }
        if (n < 0 || n >= THREADS || k < 0 || k >= PLACES || seen[n][k]) {
            bad++;
            continue;
        }
        sprintf(whole, LONG_NAME ":%d:7: runtime error: signed integer overflow: %d - %d cannot be represented in type 'int'\n", 1000 * (n + 1) + k, n, k);
        if (strncmp(line, whole, next - line) == 0 && (size_t) (next - line) == strlen(whole))
            seen[n][k] = 1;
        else
            bad++;
    }
    for (n = 0; n < THREADS; n++)
        for (k = 0; k < PLACES; k++)
            missing += !seen[n][k];
    printf("%d of the shared place, %d broken lines, %d missing\n", shared_count, bad, missing);
    check(shared_count == 1, "threads: a place they share is reported once");
    check(bad == 0, "threads: the reports are not mixed");
    check(missing == 0, "threads: no report is missing");
}

/****************************************************************************/

static void __attribute__((noinline))
without_place(struct typed *data) {
    __ubsan_handle_add_overflow(data, 1, 2);
}

static void
places_of_reports(void) {
    static struct typed data = {{NULL, 0, 0}, &t_s32}, no_line = {{"only.c", 0, 9}, &t_s32}, no_column = {{"only.c", 8, 0}, &t_s32};
    static struct { struct typed data; } again = {{{"again.c", 1, 1}, &t_s32}};
    static char name[5000];
    static struct typed long_name = {{name, 1, 1}, &t_s32};
    char *colon;
    int k;

    /* Without a place it is known by the address of the call */
    capture_begin();
    for (k = 0; k < 10; k++)
        without_place(&data);
    capture_end();
    colon = strchr(captured, ':');
    check(strncmp(captured, "0x", 2) == 0 && colon != NULL && strcmp(colon, ": runtime error: signed integer overflow: 1 + 2 cannot be represented in type 'int'\n") == 0,
          "without a place: the address of the call, once");
    check(strtoul(captured, NULL, 16) - (unsigned long) (uintptr_t) without_place < 200, "it is inside of the function that called");

    capture_begin();
    __ubsan_handle_add_overflow(&no_line, 1, 2);
    capture_end();
    check(strncmp(captured, "only.c: runtime error: ", 23) == 0, "a file without a line");
    capture_begin();
    __ubsan_handle_add_overflow(&no_column, 1, 2);
    capture_end();
    check(strncmp(captured, "only.c:8: runtime error: ", 25) == 0, "a line without a column");

    capture_begin();
    errno = 77;
    __ubsan_handle_add_overflow(&again.data, 1, 2);
    check(errno == 77, "errno is as it was after a report");
    __ubsan_handle_add_overflow(&again.data, 1, 2);
    check(errno == 77, "and after one that is not made again");
    __ubsan_handle_sub_overflow(&again.data, 1, 2);
    capture_end();
    /* With nowhere to write to, which sets errno */
    {
        static struct typed lost = {{"lost.c", 1, 1}, &t_s32};
        int error_output = dup(2);

        close(2);
        errno = 77;
        __ubsan_handle_add_overflow(&lost, 1, 2);
        k = errno;
        dup2(error_output, 2);
        close(error_output);
        check(k == 77, "errno is as it was after a report that could not be written");
    }
    check(strcmp(captured, "again.c:1:1: runtime error: signed integer overflow: 1 + 2 cannot be represented in type 'int'\n") == 0, "the same place is reported once");

    /* Longer than any buffer */
    for (k = 0; k < (int) sizeof(name) - 1; k++)
        name[k] = (char) ('a' + k % 26);
    capture_begin();
    __ubsan_handle_add_overflow(&long_name, 1, 2);
    capture_end();
    check(strncmp(captured, name, sizeof(name) - 1) == 0 && strcmp(captured + sizeof(name) - 1, ":1:1: runtime error: signed integer overflow: 1 + 2 cannot be represented in type 'int'\n") == 0,
          "a name of 4999 characters is whole");
}

#ifdef __amigaos4__
static void
no_allocation(void) {
    static struct typed data[20];
    struct mallinfo2 before, after;
    int k;

    capture_begin();
    for (k = 0; k < 20; k++) {
        struct typed one = {{"memory.c", 1, 1}, &t_s32};

        data[k] = one;
    }
    before = mallinfo2();
    for (k = 0; k < 20; k++)
        __ubsan_handle_add_overflow(&data[k], 1, 2);
    after = mallinfo2();
    capture_end();
    check(before.uordblks == after.uordblks && before.hblkhd == after.hblkhd, "20 reports leave no memory behind");
}

/* GCC 6 passes such an index as if it had 32 bits; it must not be taken for an address */
static void
short_index(void) {
    static struct two_types data[3] = {{{"i.c", 1, 1}, &t_other, &t_s64}, {{"i.c", 1, 1}, &t_other, &t_s64}, {{"i.c", 1, 1}, &t_other, &t_u64}};

    capture_begin();
    __ubsan_handle_out_of_bounds(&data[0], 3);
    __ubsan_handle_out_of_bounds(&data[1], (uintptr_t) -1);
    __ubsan_handle_out_of_bounds(&data[2], (uintptr_t) -1);
    capture_end();
    check(strcmp(captured, "i.c:1:1: runtime error: index 3 out of bounds for type 'struct thing'\n"
                           "i.c:1:1: runtime error: index -1 out of bounds for type 'struct thing'\n"
                           "i.c:1:1: runtime error: index 4294967295 out of bounds for type 'struct thing'\n") == 0, "an index of 64 bits passed in 32");
}

/* An address that nothing is mapped at must not be read */
static void
unreadable(void) {
    static struct mismatch_v1 data = {{"some/file.c", 12, 34}, &t_s32, 2, 0};

    capture_begin();
    __ubsan_handle_type_mismatch_v1(&data, 0x11);
    capture_end();
    check(strcmp(captured, "some/file.c:12:34: runtime error: load of misaligned address 0x00000011 for type 'int', which requires 4 byte alignment\n"
                           "0x00000011: note: pointer points here\n<memory cannot be printed>\n") == 0,
          "memory that is not there");
    if (failed)
        printf("%s\n", captured);
}
#endif

int
main(int argc, char **argv) {
    const char *expected;
    int k, ended;

    if (argc > 1)
        return child(argc, argv);

    for (k = 0; test_case(k, 0, 0, &expected); k++) {
        char what[40];
        const char *whole = complete(fix_address(expected));

        capture_begin();
        test_case(k, 1, 0, &expected);
        capture_end();
        sprintf(what, "case %d", k);
        check(strcmp(captured, whole) == 0, what);
        if (strcmp(captured, whole) != 0)
            printf("  expected: %s\n  got: %s\n", whole, captured);
    }

    places_of_reports();
    threads();
#ifdef __amigaos4__
    no_allocation();
    unreadable();
    short_index();
#endif

    for (k = 0; test_case(k, 0, 1, &expected); k++) {
        char arguments[40], what[60];
        const char *whole = complete(fix_address(expected));

        sprintf(arguments, "abort %d", k);
        ended = run_child(argv[0], arguments);
        sprintf(what, "case %d with _abort ends the program", k);
        check(ended == 1, what);
        sprintf(what, "case %d with _abort: the report", k);
        /* The addresses are those of this program: compared where it has none */
        if (strchr(expected, '@') == NULL && strchr(expected, '#') == NULL)
            check(strcmp(captured, whole) == 0, what);
        else
            check(strncmp(captured, whole, 40) == 0, what);
        if (ended != 1)
            printf("  ended with %d, %s\n", ended, captured);
    }
    ended = run_child(argv[0], "again");
    check(ended == 1 && strcmp(captured, FIRST_REPORT "first.c:1: runtime error: signed integer overflow: 1 + 2 cannot be represented in type 'int'\n") == 0, "a fatal report from a known place");
    options(argv[0]);

    return result();
}
