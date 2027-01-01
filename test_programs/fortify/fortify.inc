/*
 * _FORTIFY_SOURCE: each function that checks the size of its buffer does its
 * work when there is room, to the last byte, and ends the program when there
 * is not. Included by fortify.c and fortify_cpp.cpp, built with
 * -O2 -D_FORTIFY_SOURCE=2.
 *
 * The program has an abort() of its own, which goes on with the next test, so
 * that one run can try them all. fortify_abort.c is about the real one.
 */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE /* mempcpy() */
#endif
#include <fcntl.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#define MESSAGE "*** buffer overflow detected ***: terminated\n"
#define DATA_FILE "fortify_data.tmp"
#define ERROR_FILE "fortify_error.tmp"

static int passed, failed;
static jmp_buf caught;
static volatile size_t n; /* not known to the compiler */
static const char *volatile source;

static void
check(int ok, const char *what) {
    printf("%s: %s\n", ok ? "PASS" : "FAIL", what);
    if (ok)
        passed++;
    else
        failed++;
}

/* Declared in stdlib.h, so it is a C function in C++ too */
void
abort(void) {
    longjmp(caught, 1);
}

/* What was written to the standard error output since begin() */
static int saved_fd, error_fd;

static void
begin(void) {
    error_fd = open(ERROR_FILE, O_RDWR | O_CREAT | O_TRUNC, 0644);
    saved_fd = dup(2);
    dup2(error_fd, 2);
}

static const char *
error_text(const char *name) {
    static char text[1000];
    FILE *f = fopen(name, "rb");
    size_t length = 0;

    if (f != NULL) {
        length = fread(text, 1, sizeof(text) - 1, f);
        fclose(f);
    }
    text[length] = '\0';
    remove(name);
    return text;
}

static const char *
end(void) {
    dup2(saved_fd, 2);
    close(saved_fd);
    close(error_fd);
    return error_text(ERROR_FILE);
}

/* A buffer, and behind it what must not change */
struct room {
    char buffer[8];
    char guard[24];
};
static struct room room;

static void
fresh(const char *start) {
    memset(&room, '#', sizeof(room));
    memcpy(room.buffer, start, strlen(start) + 1);
}

static int
is_guard_whole(void) {
    size_t k;

    for (k = 0; k < sizeof(room.guard); k++)
        if (room.guard[k] != '#')
            return 0;
    return 1;
}

/* Runs to its end, writes no message and nothing behind the buffer */
#define FITS(statement, condition)                                                         \
    do {                                                                                   \
        const char *volatile text = NULL;                                                  \
        volatile int ended = 0;                                                            \
        begin();                                                                           \
        if (setjmp(caught) == 0) {                                                         \
            statement;                                                                     \
            ended = 1;                                                                     \
        }                                                                                  \
        text = end();                                                                      \
        check(ended && text[0] == '\0' && is_guard_whole() && (condition), #statement " fits"); \
    } while (0)

/* Is stopped, with the message, before anything behind the buffer is changed */
#define OVERFLOWS(statement)                                                                         \
    do {                                                                                             \
        const char *volatile text = NULL;                                                            \
        volatile int ended = 0;                                                                      \
        begin();                                                                                     \
        if (setjmp(caught) == 0) {                                                                   \
            statement;                                                                               \
            ended = 1;                                                                               \
        }                                                                                            \
        text = end();                                                                                \
        check(!ended && strcmp(text, MESSAGE) == 0 && is_guard_whole(), #statement " is stopped"); \
    } while (0)

/* An object of its own: with that the size is the same for every function */
static char small[8];

static int
format(int bounded, size_t size, const char *text, ...) {
    va_list arg;
    int result;

    va_start(arg, text);
    result = bounded ? vsnprintf(room.buffer, size, text, arg) : vsprintf(room.buffer, text, arg);
    va_end(arg);
    return result;
}

/* Set after a setjmp(): these must not be in a register */
static char *volatile end_of_it, *volatile got;
static volatile int result;
static volatile size_t count;
static volatile ssize_t length;

static void
strings(void) {
    source = "1234567890123456789012345678901234567890";

    fresh("");
    n = 8;
    FITS(memcpy(small, source, n), memcmp(small, "12345678", 8) == 0);
    FITS(memmove(small, source + 1, n), memcmp(small, "23456789", 8) == 0);
    FITS(end_of_it = (char *) mempcpy(small, source, n), end_of_it == small + 8 && memcmp(small, "12345678", 8) == 0);
    FITS(memset(small, 'x', n), memcmp(small, "xxxxxxxx", 8) == 0);
    FITS(bcopy(source, small, n), memcmp(small, "12345678", 8) == 0);
    FITS(bzero(small, n), memcmp(small, "\0\0\0\0\0\0\0\0", 8) == 0);
    fresh("");
    FITS(strncpy(room.buffer, source, n), memcmp(room.buffer, "12345678", 8) == 0);
    fresh("");
    FITS(end_of_it = stpncpy(room.buffer, source, n), end_of_it == room.buffer + 8);

    n = 9;
    OVERFLOWS(memcpy(small, source, n));
    OVERFLOWS(memmove(small, source, n));
    OVERFLOWS(end_of_it = (char *) mempcpy(small, source, n));
    OVERFLOWS(memset(small, 'x', n));
    OVERFLOWS(bcopy(source, small, n));
    OVERFLOWS(bzero(small, n));
    fresh("");
    OVERFLOWS(strncpy(room.buffer, source, n));
    OVERFLOWS(end_of_it = stpncpy(room.buffer, source, n));
    n = (size_t) -1;
    OVERFLOWS(memcpy(small, source, n));

    /* 7 characters and the end */
    source = "1234567";
    fresh("");
    FITS(strcpy(room.buffer, source), strcmp(room.buffer, "1234567") == 0);
    fresh("");
    FITS(end_of_it = stpcpy(room.buffer, source), end_of_it == room.buffer + 7 && strcmp(room.buffer, "1234567") == 0);
    source = "12345678";
    fresh("");
    OVERFLOWS(strcpy(room.buffer, source));
    OVERFLOWS(end_of_it = stpcpy(room.buffer, source));

    source = "4567";
    fresh("123");
    FITS(strcat(room.buffer, source), strcmp(room.buffer, "1234567") == 0);
    source = "45678";
    fresh("123");
    OVERFLOWS(strcat(room.buffer, source));
    source = "";
    fresh("");
    memset(room.buffer, 'x', n = 8);
    room.guard[3] = '\0';
    begin();
    if (setjmp(caught) == 0) {
        strcat(room.buffer, source);
        check(0, "strcat() to a string without an end is stopped");
    } else {
        check(1, "strcat() to a string without an end is stopped");
    }
    end();

    source = "45678901234567890";
    n = 4;
    fresh("123");
    FITS(strncat(room.buffer, source, n), strcmp(room.buffer, "1234567") == 0);
    n = 5;
    fresh("123");
    OVERFLOWS(strncat(room.buffer, source, n));
    source = "4567";
    n = 100;
    fresh("123");
    FITS(strncat(room.buffer, source, n), strcmp(room.buffer, "1234567") == 0);

    /* A size that is not known: nothing is checked and nothing is broken */
    {
        char *volatile hidden = room.buffer;

        source = "abc";
        fresh("");
        FITS(strcpy(hidden, source), strcmp(room.buffer, "abc") == 0);
        FITS(strcat(hidden, source), strcmp(room.buffer, "abcabc") == 0);
        FITS(sprintf(hidden, "%s%d", source, 12), strcmp(room.buffer, "abc12") == 0);
        n = 3;
        FITS(memcpy(hidden, source, n), strcmp(room.buffer, "abc12") == 0);
    }
}

static void
prints(void) {
    int position = 0;
    char *volatile no_buffer = NULL;

    source = "567";
    fresh("");
    FITS(result = sprintf(room.buffer, "%d%s", 1234, source), result == 7 && strcmp(room.buffer, "1234567") == 0);
    FITS(result = format(0, 0, "%s%.1f", source, 2.5), result == 6 && strcmp(room.buffer, "5672.5") == 0);
    source = "5678";
    fresh("");
    OVERFLOWS(result = sprintf(room.buffer, "%d%s", 1234, source));
    OVERFLOWS(result = format(0, 0, "%d%s", 1234, source));

    n = 8;
    fresh("");
    FITS(result = snprintf(room.buffer, n, "%d%s", 1234, source), result == 8 && strcmp(room.buffer, "1234567") == 0);
    FITS(result = format(1, n, "%s%d", source, 12345), result == 9 && strcmp(room.buffer, "5678123") == 0);
    n = 9;
    fresh("");
    OVERFLOWS(result = snprintf(room.buffer, n, "%d", 1));
    OVERFLOWS(result = format(1, n, "%d", 1));
    n = 0;
    FITS(result = snprintf(no_buffer, n, "%d", 123), result == 3);

    /* %n is not refused, wherever the format is */
    {
        static char writable[] = "12%n34";

        fresh("");
        FITS(sprintf(room.buffer, writable, &position), position == 2 && strcmp(room.buffer, "1234") == 0);
    }
}

static void
input(void) {
    FILE *f = fopen(DATA_FILE, "wb");
    size_t one = 1;
    int fd, pair[2];

    fputs("123456\n123456789012345678901234567890\n", f);
    fclose(f);

    f = fopen(DATA_FILE, "rb");
    n = 8;
    fresh("");
    FITS(got = fgets(room.buffer, (int) n, f), got == room.buffer && strcmp(room.buffer, "123456\n") == 0);
    n = 9;
    fresh("");
    OVERFLOWS(got = fgets(room.buffer, (int) n, f));
    n = 4;
    FITS(count = fread(small, 2, n, f), count == 4 && memcmp(small, "12345678", 8) == 0);
    n = 8;
    FITS(count = fread(small, one, n, f), count == 8);
    n = 5;
    OVERFLOWS(count = fread(small, 2, n, f));
    n = (size_t) -1 / 2 + 2; /* times 2 is 2 */
    OVERFLOWS(count = fread(small, 2, n, f));
    fclose(f);

    fd = open(DATA_FILE, O_RDONLY);
    n = 8;
    FITS(length = read(fd, small, n), length == 8 && memcmp(small, "123456\n1", 8) == 0);
    n = 9;
    OVERFLOWS(length = read(fd, small, n));
    close(fd);
    remove(DATA_FILE);

    /* Sockets may not be there: that the call comes back is enough then */
    pair[0] = pair[1] = -1;
    n = 8;
    FITS(length = recv(pair[0], small, n, 0), length == -1);
    FITS(length = recvfrom(pair[0], small, n, 0, NULL, NULL), length == -1);
    n = 9;
    OVERFLOWS(length = recv(pair[0], small, n, 0));
    OVERFLOWS(length = recvfrom(pair[0], small, n, 0, NULL, NULL));

    {
        static char path[1024];

        n = sizeof(path);
        FITS(got = getcwd(path, n), got == path);
        n = sizeof(path) + 1;
        OVERFLOWS(got = getcwd(path, n));
    }
}

/* Those that GCC can call but the headers do not use, straight by their name */
#ifdef __cplusplus
extern "C" {
#endif
extern int __printf_chk(int flag, const char *format, ...);
extern int __fprintf_chk(FILE *stream, int flag, const char *format, ...);
extern int __vprintf_chk(int flag, const char *format, va_list arg);
extern int __vfprintf_chk(FILE *stream, int flag, const char *format, va_list arg);
#ifdef __cplusplus
}
#endif

static int
print_list(FILE *f, const char *text, ...) {
    va_list arg;
    int result;

    va_start(arg, text);
    result = f != NULL ? __vfprintf_chk(f, 1, text, arg) : __vprintf_chk(1, text, arg);
    va_end(arg);
    return result;
}

static void
others(void) {
    FILE *f = fopen(DATA_FILE, "wb");

    fresh("");
    FITS(result = __fprintf_chk(f, 1, "%s-%d;", "a", 1), result == 4);
    FITS(result = print_list(f, "%s-%.1f", "b", 2.5), result == 5);
    fclose(f);
    check(strcmp(error_text(DATA_FILE), "a-1;b-2.5") == 0, "__fprintf_chk() and __vfprintf_chk() write");

    fflush(stdout);
    FITS(result = __printf_chk(1, "%s-%d\n", "printed", 1), result == 10);
    FITS(result = print_list(NULL, "%s-%d\n", "printed", 2), result == 10);
}

static int
run(void) {
    strings();
    prints();
    input();
    others();

    printf("%d passed, %d failed\n", passed, failed);
    return failed != 0 ? 20 : 0;
}
