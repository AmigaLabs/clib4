/* getenv() and a '=' in the name (issue #577): there is no such variable. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int bad;

static void
check(const char *name, const char *want) {
    const char *got = getenv(name);
    int ok = got == want || (got != NULL && want != NULL && strcmp(got, want) == 0);

    printf("%s: getenv(\"%s\") is %s\n", ok ? "PASS" : "FAIL", name, got ? got : "NULL");
    if (!ok)
        bad = 1;
}

int main(void) {
    setenv("GNT", "bar=baz", 1);
    check("GNT", "bar=baz");
    check("GNT=", NULL);
    check("GNT=bar", NULL);
    check("GN", NULL);
    check("GNTX", NULL);
    check("", NULL);
    unsetenv("GNT");
    check("GNT", NULL);
    printf("%s\n", bad ? "FAIL" : "PASS");
    return bad ? 10 : 0;
}
