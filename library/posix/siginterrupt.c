/*
 * $Id: siginterrupt.c,v 1.0 2026-12-20 12:00:00 clib4devs Exp $
*/

#ifndef _SIGNAL_HEADERS_H
#include "signal_headers.h"
#endif /* _SIGNAL_HEADERS_H */

/* XSI siginterrupt(): with flag 0, a call interrupted by sig's handler is
 * to be restarted (SA_RESTART); otherwise it fails with EINTR. Kept in the
 * signal's action, which sigaction() reports. clib4 does not restart calls
 * itself: an interrupted call fails with EINTR either way. */
int
siginterrupt(int sig, int flag) {
    struct sigaction sa;

    if (sigaction(sig, NULL, &sa) != 0)
        return -1;

    if (flag)
        sa.sa_flags &= ~SA_RESTART;
    else
        sa.sa_flags |= SA_RESTART;

    return sigaction(sig, &sa, NULL);
}
