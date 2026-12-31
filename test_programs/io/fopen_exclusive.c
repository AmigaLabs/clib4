/*
 * The 'x' of fopen() and freopen() (C11 7.21.5.3): "wx" makes a new file and
 * fails with EEXIST when the name exists, without touching what is there.
 * Every other mode keeps opening an existing file.
 */
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#define NAME "RAM:fopen_exclusive.tmp"
#define LINK "RAM:fopen_exclusive.lnk"

static int bad;

static void
check(const char *what, int ok) {
    printf("%s: %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok)
        bad = 1;
}

/* NAME, holding "old" */
static void
make_old(void) {
    FILE *f = fopen(NAME, "w");

    if (f != NULL) {
        fputs("old", f);
        fclose(f);
    }
}

static int
holds(const char *text) {
    char got[32] = "";
    FILE *f = fopen(NAME, "r");

    if (f == NULL)
        return 0;
    if (fgets(got, sizeof(got), f) == NULL)
        got[0] = '\0';
    fclose(f);
    return strcmp(got, text) == 0;
}

int
main(void) {
    static const char *const exclusive[] = {"wx", "wbx", "w+x", "w+bx", "wb+x", "wxb", "ax", "a+x"};
    static const char *const other[] = {"r", "rb", "r+", "w", "wb", "w+", "wb+", "a", "a+"};
    char what[100], got[8] = "";
    FILE *f, *g;
    size_t i;
    int err;

    remove(LINK);

    for (i = 0; i < sizeof(exclusive) / sizeof(exclusive[0]); i++) {
        make_old();
        errno = 0;
        f = fopen(NAME, exclusive[i]);
        err = errno;
        if (f != NULL)
            fclose(f);
        snprintf(what, sizeof(what), "\"%s\", the file exists: NULL and EEXIST (errno %d)", exclusive[i], err);
        check(what, f == NULL && err == EEXIST);
        snprintf(what, sizeof(what), "\"%s\", the file exists: it keeps what it holds", exclusive[i]);
        check(what, holds("old"));

        remove(NAME);
        f = fopen(NAME, exclusive[i]);
        if (f != NULL) {
            fputs("new", f);
            fclose(f);
        }
        snprintf(what, sizeof(what), "\"%s\", no such file: made and written", exclusive[i]);
        check(what, f != NULL && holds("new"));
    }

    remove(NAME);
    f = fopen(NAME, "w+x");
    if (f != NULL) {
        fputs("both", f);
        rewind(f);
        if (fgets(got, sizeof(got), f) == NULL)
            got[0] = '\0';
        fclose(f);
    }
    check("\"w+x\" reads back what it wrote", strcmp(got, "both") == 0);

    for (i = 0; i < sizeof(other) / sizeof(other[0]); i++) {
        make_old();
        f = fopen(NAME, other[i]);
        if (f != NULL)
            fclose(f);
        snprintf(what, sizeof(what), "\"%s\" opens a file that exists", other[i]);
        check(what, f != NULL);
    }

    /* A soft link is a name that exists, also without its target */
    remove(NAME);
    if (symlink(NAME, LINK) == 0) {
        errno = 0;
        f = fopen(LINK, "wx");
        err = errno;
        if (f != NULL)
            fclose(f);
        snprintf(what, sizeof(what), "\"wx\", a link without target: NULL and EEXIST (errno %d)", err);
        check(what, f == NULL && err == EEXIST);
        check("... and the target was not made", access(NAME, F_OK) != 0);
        remove(LINK);
    } else
        printf("no soft links here: %s\n", strerror(errno));

    make_old();
    f = fopen("NIL:", "w");
    if (f != NULL) {
        errno = 0;
        g = freopen(NAME, "wx", f);
        err = errno;
        if (g != NULL)
            fclose(g);
        snprintf(what, sizeof(what), "freopen \"wx\", the file exists: NULL and EEXIST (errno %d)", err);
        check(what, g == NULL && err == EEXIST);
        check("... and it keeps what it holds", holds("old"));
    } else
        check("fopen of NIL:", 0);

    remove(NAME);
    f = fopen("NIL:", "w");
    if (f != NULL) {
        g = freopen(NAME, "wx", f);
        if (g != NULL) {
            fputs("new", g);
            fclose(g);
        }
        check("freopen \"wx\", no such file: made and written", g != NULL && holds("new"));
    } else
        check("fopen of NIL:", 0);

    remove(NAME);
    printf("%s\n", bad ? "FAIL" : "PASS");
    return bad ? 10 : 0;
}
