/*
 * $Id: chk_fail.c,v 1.0 2026-12-31 12:00:00 clib4devs Exp $
 */
#include <stdlib.h>
#include <unistd.h>

#include "fortify.h"

/* The stack may be damaged already, so as little as possible happens here */
void
__chk_fail(void) {
    static const char message[] = "*** buffer overflow detected ***: terminated\n";

    if (write(STDERR_FILENO, message, sizeof(message) - 1) < 0) {
        /* nobody can be told */
    }

    for (;;)
        abort();
}
