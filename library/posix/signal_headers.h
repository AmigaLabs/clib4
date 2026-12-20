/*
 * $Id: signal_headers.h,v 1.8 2006-01-08 12:04:24 clib4devs Exp $
*/

#ifndef _SIGNAL_HEADERS_H
#define _SIGNAL_HEADERS_H

/****************************************************************************/

#ifndef EXEC_LIBRARIES_H
#include <exec/libraries.h>
#endif /* EXEC_LIBRARIES_H */

#ifndef DOS_DOSEXTENS_H
#include <dos/dosextens.h>
#endif /* DOS_DOSEXTENS_H */

/****************************************************************************/

#ifndef PROTO_EXEC_H
#include <proto/exec.h>
#endif /* PROTO_EXEC_H */

#ifndef PROTO_DOS_H
#include <proto/dos.h>
#endif /* PROTO_DOS_H */

/****************************************************************************/

#include <signal.h>
#include <stdlib.h>
#include <stdio.h>
#include <errno.h>
#include <dos.h>

/****************************************************************************/

#ifndef _MACROS_H
#include "macros.h"
#endif /* _MACROS_H */

#ifndef _DEBUG_H
#include "debug.h"
#endif /* _DEBUG_H */

/****************************************************************************/

typedef void (*signal_handler_t)(int sig);

/* A thread in sigtimedwait() (on its stack, in __clib4->__sigwaiters under
 * __itimer_semaphore): raise() of a signal in sw_Mask that it keeps pending
 * signals sw_Task with sw_Signal. */
struct __sigwaiter {
    struct MinNode sw_Node;
    struct Task *sw_Task;
    uint32 sw_Mask;
    uint32 sw_Signal;
};

extern void __sigwait_ring(struct _clib4 *__clib4, int sig);

#ifndef _STDLIB_HEADERS_H
#include "stdlib_headers.h"
#endif /* _STDLIB_HEADERS_H */

/****************************************************************************/

#endif /* _SIGNAL_HEADERS_H */
