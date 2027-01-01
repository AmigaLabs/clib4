/*
 * For the tests of libubsan: what a piece of code writes to the standard
 * error output, compared to what it has to be.
 */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define CAPTURE_FILE "ubsan_capture.tmp"

static int failed, passed;
static char captured[200000];
static int capture_fd = -1, saved_fd = -1;

static void
check(int ok, const char *what) {
    printf("%s: %s\n", ok ? "PASS" : "FAIL", what);
    if (ok)
        passed++;
    else
        failed++;
}

static void
capture_begin(void) {
    fflush(stderr);
    capture_fd = open(CAPTURE_FILE, O_RDWR | O_CREAT | O_TRUNC, 0644);
    saved_fd = dup(2);
    if (capture_fd < 0 || saved_fd < 0 || dup2(capture_fd, 2) != 2) {
        printf("FAIL: cannot capture the standard error output\n");
        exit(20);
    }
}

static char *
read_captured(const char *name) {
    size_t length = 0;
    FILE *f = fopen(name, "rb");

    captured[0] = '\0';
    if (f != NULL) {
        length = fread(captured, 1, sizeof(captured) - 1, f);
        fclose(f);
    }
    captured[length] = '\0';
    return captured;
}

static char *
capture_end(void) {
    fflush(stderr);
    dup2(saved_fd, 2);
    close(saved_fd);
    close(capture_fd);
    read_captured(CAPTURE_FILE);
    remove(CAPTURE_FILE);
    return captured;
}

/* Skips "FILE:LINE:" and a column and ": runtime error: ", or returns NULL */
static const char *
skip_location(const char *text, const char *file, int line) {
    char start[512];
    int column;

    sprintf(start, "%s:%d:", file, line);
    if (strncmp(text, start, strlen(start)) != 0)
        return NULL;
    text += strlen(start);
    column = atoi(text);
    text += strspn(text, "0123456789");
    if (column <= 0 || strncmp(text, ": runtime error: ", 17) != 0)
        return NULL;
    return text + 17;
}

static void __attribute__((unused))
expect_report(const char *file, int line, const char *what, const char *expected) {
    const char *got = capture_end(), *text = skip_location(got, file, line);
    int ok = text != NULL && strcmp(text, expected) == 0;

    check(ok, what);
    if (!ok)
        printf("  expected at line %d: %s  got: %s\n", line, expected, got);
}

static void __attribute__((unused))
expect_nothing(const char *what) {
    const char *got = capture_end();

    check(got[0] == '\0', what);
    if (got[0] != '\0')
        printf("  got: %s\n", got);
}

/* The statement has to be on the line of the macro */
#define REPORTS(statement, expected)                          \
    do {                                                      \
        capture_begin();                                      \
        statement;                                            \
        expect_report(__FILE__, __LINE__, #statement, expected); \
    } while (0)

#define SILENT(statement)           \
    do {                            \
        capture_begin();            \
        statement;                  \
        expect_nothing(#statement " is silent"); \
    } while (0)

static int
result(void) {
    printf("%d passed, %d failed\n", passed, failed);
    return failed != 0 ? 20 : 0;
}
