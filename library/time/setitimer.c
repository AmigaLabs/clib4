/*
 * $Id: time_setitimer.c,v 1.1 2026-12-20 18:06:24 clib4devs Exp $
 *
 */

#ifndef _UNISTD_HEADERS_H
#include "unistd_headers.h"
#endif /* _UNISTD_HEADERS_H */

#ifndef _TIME_HEADERS_H
#include "time_headers.h"
#endif /* _TIME_HEADERS_H */

/* How the timer process works: see itimer_tasks.c */

static APTR
hook_function(struct Hook *hook, APTR userdata, struct Process *process) {
    uint32 pid = (uint32) userdata;
    (void) (hook);

    if (process->pr_ProcessID == pid) {
        return process;
    }

    return 0;
}

/* The timer of the calling thread; or, called on a timer process (from a
 * SIGALRM handler), that timer, with *on_timer TRUE. Under __itimer_semaphore. */
struct TimerNode *
__itimer_find(struct _clib4 *__clib4, BOOL *on_timer) {
    struct Task *me = FindTask(NULL);
    struct TimerNode *node;

    *on_timer = FALSE;
    for (node = (struct TimerNode *) __clib4->tmr_real_list.mlh_Head;
         node->tn_Node.mln_Succ != NULL;
         node = (struct TimerNode *) node->tn_Node.mln_Succ) {
        if (node->tn_ThreadID == (uint32) me)
            return node;
        if ((struct Task *) node->tn_Process == me) {
            *on_timer = TRUE;
            return node;
        }
    }

    return NULL;
}

/* Wait until the timer process has ended. Only its parent may wait for it. */
static void
itimer_wait_end(uint32 pid) {
    if (pid == 0)
        return;

    /* Not implemented by dos.library 53.x (raises an AG_Obsolete alert) */
    if (((struct Library *) IDOS->Data.LibBase)->lib_Version >= 54) {
        WaitForChildExit(pid);
    } else {
        struct Hook h = {{NULL, NULL}, (HOOKFUNC) hook_function, NULL, NULL};

        while (ProcessScan(&h, (CONST_APTR) pid, 0) > 0)
            Delay(1);
    }
}

static void
itimer_free(struct TimerNode *node) {
    if (node->tn_ReplyPort != NULL)
        FreeSysObject(ASOT_PORT, node->tn_ReplyPort);
    FreeVec(node);
}

/* Send a command to the timer process and wait for its reply. The owner only. */
static void
itimer_command(struct TimerNode *node, int command, struct itimerval *value) {
    struct itimer_msg msg;

    memset(&msg, 0, sizeof(msg));
    msg.im_Message.mn_Node.ln_Type = NT_MESSAGE;
    msg.im_Message.mn_ReplyPort = node->tn_ReplyPort;
    msg.im_Message.mn_Length = sizeof(msg);
    msg.im_Command = command;
    if (value != NULL)
        msg.im_Value = *value;

    PutMsg(node->tn_Port, &msg.im_Message);
    while (GetMsg(node->tn_ReplyPort) != &msg.im_Message)
        WaitPort(node->tn_ReplyPort);

    if (value != NULL)
        *value = msg.im_Value;
}

/* A timer for the calling thread, armed with value. NULL if it could not be made. */
static struct TimerNode *
itimer_create(struct _clib4 *__clib4, const struct itimerval *value) {
    struct Task *me = FindTask(NULL);
    struct TimerNode *node;
    struct itimer_msg start;
    struct Process *proc;
    BPTR output;

    node = AllocVecTags(sizeof(struct TimerNode), AVT_Type, MEMF_SHARED, AVT_ClearWithValue, 0, TAG_DONE);
    if (node == NULL)
        return NULL;

    node->tn_ReplyPort = AllocSysObjectTags(ASOT_PORT, TAG_DONE);
    if (node->tn_ReplyPort == NULL) {
        itimer_free(node);
        return NULL;
    }
    node->tn_ThreadID = (uint32) me;
    node->tn_Owner = me;

    memset(&start, 0, sizeof(start));
    start.im_Message.mn_Node.ln_Type = NT_MESSAGE;
    start.im_Message.mn_ReplyPort = node->tn_ReplyPort;
    start.im_Message.mn_Length = sizeof(start);
    start.im_Command = ITIMER_CMD_START;
    start.im_Value = *value;
    node->tn_Startup = &start;

    /* In the list before the process runs: a handler of a timer that expires
     * at once must find its node (__itimer_find()) */
    ObtainSemaphore(__clib4->__itimer_semaphore);
    AddTail((struct List *) &__clib4->tmr_real_list, (struct Node *) &node->tn_Node);
    ReleaseSemaphore(__clib4->__itimer_semaphore);

    output = Output() != ZERO ? DupFileHandle(Output()) : ZERO;
    proc = CreateNewProcTags(
            NP_Name,        "ITIMER_TASK",
            NP_Start,       itimer_real_task,
            NP_Child,       TRUE,
            NP_UserData,    node,
            /* The timer process uses no path. Without this, DOS gives it a
               lock on the caller's current directory, which stays until the
               timer ends, and that directory cannot be deleted meanwhile. */
            NP_CurrentDir,  ZERO,
            NP_Output,      output,
            NP_CloseOutput, output != ZERO,
            TAG_END);
    if (proc == NULL) {
        if (output != ZERO)
            Close(output);
        start.im_Command = 0;
    } else {
        while (GetMsg(node->tn_ReplyPort) != &start.im_Message)
            WaitPort(node->tn_ReplyPort);
    }
    node->tn_Startup = NULL;

    if (start.im_Command != ITIMER_CMD_STARTED) {
        ObtainSemaphore(__clib4->__itimer_semaphore);
        Remove((struct Node *) &node->tn_Node);
        ReleaseSemaphore(__clib4->__itimer_semaphore);
        if (proc != NULL)
            itimer_wait_end(node->tn_ProcessID);
        itimer_free(node);
        return NULL;
    }

    return node;
}

/* End the timer of the calling thread, if it has one */
void
killitimer(void) {
    struct _clib4 *__clib4 = __CLIB4;
    struct TimerNode *node;
    BOOL on_timer;

    if (__clib4 == NULL || __clib4->__itimer_semaphore == NULL)
        return;

    ObtainSemaphore(__clib4->__itimer_semaphore);
    node = __itimer_find(__clib4, &on_timer);
    ReleaseSemaphore(__clib4->__itimer_semaphore);

    /* Only the owner ends its timer */
    if (node == NULL || on_timer)
        return;

    SHOWMSG("Ending the timer process");
    /* tn_Port is NULL if it ended on SIGBREAKF_CTRL_F. The node stays in the
     * list until the process has replied: a handler running there meanwhile
     * must still find it. */
    if (node->tn_Port != NULL)
        itimer_command(node, ITIMER_CMD_QUIT, NULL);
    ObtainSemaphore(__clib4->__itimer_semaphore);
    Remove((struct Node *) &node->tn_Node);
    ReleaseSemaphore(__clib4->__itimer_semaphore);
    itimer_wait_end(node->tn_ProcessID);
    itimer_free(node);
    SHOWMSG("Done");
}

int
__setitimer(int which, const struct itimerval *new_value, struct itimerval *old_value) {
    struct _clib4 *__clib4 = __CLIB4;
    struct TimerNode *node;
    struct itimerval value;
    BOOL on_timer;

    ENTER();

    if (new_value == NULL) {
        __set_errno_r(__clib4, EFAULT);
        RETURN(-1);
        return -1;
    }

    switch (which) {
        case -1: /* alarm() */
        case ITIMER_REAL:
            value = *new_value;

            ObtainSemaphore(__clib4->__itimer_semaphore);
            node = __itimer_find(__clib4, &on_timer);
            if (node != NULL && on_timer) {
                /* A SIGALRM handler, on the timer process: the process arms
                 * the new value when the handler returns */
                if (old_value != NULL)
                    __itimer_get(__clib4, node, old_value);
                node->tn_New = value;
                node->tn_Changed = TRUE;
                ReleaseSemaphore(__clib4->__itimer_semaphore);
                break;
            }
            if (node != NULL && node->tn_Port == NULL) {
                /* Its process ended on SIGBREAKF_CTRL_F */
                Remove((struct Node *) &node->tn_Node);
                ReleaseSemaphore(__clib4->__itimer_semaphore);
                itimer_wait_end(node->tn_ProcessID);
                itimer_free(node);
                node = NULL;
            } else {
                ReleaseSemaphore(__clib4->__itimer_semaphore);
            }

            if (node != NULL) {
                /* Replied once the process has taken the new value: no
                   SIGALRM of the old one after this */
                itimer_command(node, ITIMER_CMD_SET, &value);
                if (old_value != NULL)
                    *old_value = value;
            } else {
                if (old_value != NULL)
                    memset(old_value, 0, sizeof(*old_value));
                if (value.it_value.tv_sec != 0 || value.it_value.tv_usec != 0) {
                    if (itimer_create(__clib4, &value) == NULL) {
                        __set_errno_r(__clib4, EAGAIN);
                        RETURN(-1);
                        return -1;
                    }
                }
            }
            break;
        case ITIMER_VIRTUAL:
        case ITIMER_PROF:
            __set_errno_r(__clib4, ENOSYS);
            RETURN(-1);
            return -1;
        default:
            __set_errno_r(__clib4, EINVAL);
            RETURN(-1);
            return -1;
    }

    RETURN(0);
    return 0;
}

static BOOL
valid_timeval(const struct timeval *tv) {
    return tv->tv_sec >= 0 && tv->tv_usec >= 0 && tv->tv_usec < 1000000;
}

int
setitimer(int which, const struct itimerval *new_value, struct itimerval *old_value) {

    if (which < ITIMER_REAL || which > ITIMER_PROF) {
        __set_errno(EINVAL);
        return -1;
    }

    if (new_value == NULL) {
        __set_errno(EFAULT);
        return -1;
    }

    if (!valid_timeval(&new_value->it_value) || !valid_timeval(&new_value->it_interval)) {
        __set_errno(EINVAL);
        return -1;
    }

    return __setitimer(which, new_value, old_value);
}
