/*
  $Id: pthread_create.c,v 1.00 2022-07-18 12:09:49 clib4devs Exp $

  Copyright (C) 2014 Szilard Biro
  Copyright (C) 2018 Harry Sintonen
  Copyright (C) 2019 Stefan "Bebbo" Franke - AmigaOS 3 port

  This software is provided 'as-is', without any express or implied
  warranty.  In no event will the authors be held liable for any damages
  arising from the use of this software.

  Permission is granted to anyone to use this software for any purpose,
  including commercial applications, and to alter it and redistribute it
  freely, subject to the following restrictions:

  1. The origin of this software must not be misrepresented; you must not
     claim that you wrote the original software. If you use this software
     in a product, an acknowledgment in the product documentation would be
     appreciated but is not required.
  2. Altered source versions must be plainly marked as such, and must not be
     misrepresented as being the original software.
  3. This notice may not be removed or altered from any source distribution.
*/

#ifndef _TIME_HEADERS_H
#include "time_headers.h"
#endif /* _TIME_HEADERS_H */

#ifndef _STDIO_HEADERS_H
#include "stdio_headers.h"
#endif /* _STDIO_HEADERS_H */

#ifndef _UNISTD_HEADERS_H
#include "unistd_headers.h"
#endif /* _UNISTD_HEADERS_H */

#include "common.h"
#include "pthread.h"
#include "../shared_library/reap.h"

extern struct DOSIFace *_IDOS;
extern struct Interface *IClib4;      /* clib4.library's main interface, as the stubs use it */

/* The first clib4.library that starts a program's threads itself (__reap_start_thread, interface offset 4540). */
#define START_THREAD_VERSION    2
#define START_THREAD_REVISION   6

/* An older clib4.library has no vector there: the call would jump through what follows its vector table. */
static BOOL
library_starts_threads(void) {
    const struct Library *lib = IClib4 != NULL ? (const struct Library *) IClib4->Data.LibBase : NULL;

    return lib != NULL && (lib->lib_Version > START_THREAD_VERSION ||
                           (lib->lib_Version == START_THREAD_VERSION && lib->lib_Revision >= START_THREAD_REVISION));
}

static APTR
hook_function(struct Hook *hook, APTR userdata, struct Process *process) {
    uint32 pid = (uint32) userdata;
    (void) (hook);

    if (process->pr_ProcessID == pid) {
        return process;
    }

    return 0;
}

// This is duplicate of killitimer() present in clib4 but is needed since it isn't exposed into interface
static void killitimer_by_thread(uint32 threadID) {
    struct _clib4 *__clib4 = __CLIB4;
    struct TimerNode *node, *next;
    
    /* Scan the timer list for timers belonging to the specified thread */
    for (node = (struct TimerNode *)__clib4->tmr_real_list.mlh_Head;
         (next = (struct TimerNode *)node->tn_Node.mln_Succ) != NULL;
         node = next) {
        
        if (node->tn_ThreadID == threadID) {
            struct Hook h = {{NULL, NULL}, (HOOKFUNC) hook_function, NULL, NULL};
            int32 pid, process;
            
            pid = node->tn_Process->pr_ProcessID;
            /* Scan for process */
            process = ProcessScan(&h, (CONST_APTR) pid, 0);
            D(("Scan for process %ld (%ld) of thread %lu..\n", process, pid, threadID));
            
            while (process > 0) {
                D(("Waiting for process %ld to close..\n", pid));
                /* Send a SIGBREAKF_CTRL_F signal until the timer task return in Wait and can get the signal */
                Signal((struct Task *)node->tn_Process, SIGBREAKF_CTRL_F);
                process = ProcessScan(&h, (CONST_APTR) pid, 0);
                Delay(10);
            }
            
            SHOWMSG("Process closed.. Wait For Child\n");
            /* Not implemented by dos.library 53.x (raises an AG_Obsolete alert);
             * the loop above already waited for the process to go away. */
            if (((struct Library *) IDOS->Data.LibBase)->lib_Version >= 54)
                WaitForChildExit(pid);
            SHOWMSG("Done\n");
            
            /* Remove from list and free */
            Remove((struct Node *)&node->tn_Node);
            FreeVec(node);
			node = NULL;
        }
    }
}

/*
 * __clib4_swapcall(self, swapfn, sss, body, arg): swapfn(self, sss), the
 * exec StackSwap; then body(arg) on the stack it moved to; then swapfn(self,
 * sss) again with the same structure, and body's result. Between the swaps
 * only callee-saved registers are used: no local of the caller's frame is
 * read or written while sp is on the other stack.
 */
uint32 __clib4_swapcall(APTR self, APTR swapfn, struct StackSwapStruct *sss, uint32 (*body)(ThreadInfo *),
                        ThreadInfo *arg);
#if defined(__arm__)
__asm__(
    "    .text\n"
    "    .arm\n"
    "    .align  2\n"
    "    .globl  __clib4_swapcall\n"
    "    .type   __clib4_swapcall, %function\n"
    "__clib4_swapcall:\n"
    "    .fnstart\n"
    "    .cantunwind\n"
    "    push    {r4-r8, lr}\n"
    "    mov     r4, r0\n"
    "    mov     r5, r1\n"
    "    mov     r6, r2\n"
    "    mov     r7, r3\n"
    "    ldr     r8, [sp, #24]\n"
    "    mov     r1, r6\n"
    "    blx     r5\n"
    "    mov     r0, r8\n"
    "    blx     r7\n"
    "    mov     r8, r0\n"
    "    mov     r0, r4\n"
    "    mov     r1, r6\n"
    "    blx     r5\n"
    "    mov     r0, r8\n"
    "    pop     {r4-r8, pc}\n"
    "    .fnend\n"
    "    .size   __clib4_swapcall, . - __clib4_swapcall\n"
);
#elif defined(__aarch64__)
__asm__(
    "    .text\n"
    "    .p2align 2\n"
    "    .globl  __clib4_swapcall\n"
    "    .type   __clib4_swapcall, %function\n"
    "__clib4_swapcall:\n"
    "    stp     x29, x30, [sp, #-64]!\n"
    "    mov     x29, sp\n"
    "    stp     x19, x20, [sp, #16]\n"
    "    stp     x21, x22, [sp, #32]\n"
    "    str     x23, [sp, #48]\n"
    "    mov     x19, x0\n"
    "    mov     x20, x1\n"
    "    mov     x21, x2\n"
    "    mov     x22, x3\n"
    "    mov     x23, x4\n"
    "    mov     x1, x21\n"
    "    blr     x20\n"
    "    mov     x0, x23\n"
    "    blr     x22\n"
    "    mov     w23, w0\n"
    "    mov     x0, x19\n"
    "    mov     x1, x21\n"
    "    blr     x20\n"
    "    mov     w0, w23\n"
    "    ldr     x23, [sp, #48]\n"
    "    ldp     x21, x22, [sp, #32]\n"
    "    ldp     x19, x20, [sp, #16]\n"
    "    ldp     x29, x30, [sp], #64\n"
    "    ret\n"
    "    .size   __clib4_swapcall, . - __clib4_swapcall\n"
);
#else
__asm__(
    "    .text\n"
    "    .align  2\n"
    "    .globl  __clib4_swapcall\n"
    "    .type   __clib4_swapcall, @function\n"
    "__clib4_swapcall:\n"
    "    stwu    1, -48(1)\n"
    "    mflr    0\n"
    "    stw     0, 52(1)\n"
    "    stw     27, 28(1)\n"
    "    stw     28, 32(1)\n"
    "    stw     29, 36(1)\n"
    "    stw     30, 40(1)\n"
    "    stw     31, 44(1)\n"
    "    mr      27, 3\n"
    "    mr      28, 4\n"
    "    mr      29, 5\n"
    "    mr      30, 6\n"
    "    mr      31, 7\n"
    "    mtctr   28\n"
    "    mr      4, 29\n"
    "    bctrl\n"
    "    mtctr   30\n"
    "    mr      3, 31\n"
    "    bctrl\n"
    "    mr      31, 3\n"
    "    mtctr   28\n"
    "    mr      3, 27\n"
    "    mr      4, 29\n"
    "    bctrl\n"
    "    mr      3, 31\n"
    "    lwz     0, 52(1)\n"
    "    mtlr    0\n"
    "    lwz     27, 28(1)\n"
    "    lwz     28, 32(1)\n"
    "    lwz     29, 36(1)\n"
    "    lwz     30, 40(1)\n"
    "    lwz     31, 44(1)\n"
    "    addi    1, 1, 48\n"
    "    blr\n"
    "    .size   __clib4_swapcall, . - __clib4_swapcall\n"
);
#endif

/*
 * The thread from its start-up reply to its timer kill: on the caller-given
 * stack when there is one, so that pthread_exit's longjmp lands here, before
 * the swap back.
 */
static uint32
ThreadBody(ThreadInfo *inf) {
    struct Process *startedTask = (struct Process *) FindTask(NULL);
	struct newThreadMessage *newThreadMessage = (struct newThreadMessage *) startedTask->pr_EntryData;
    struct _clib4 *__clib4 = (struct _clib4 *) startedTask->pr_UID;

	ReplyMsg(&newThreadMessage->message);

    /* Allocate cancel signal for ALL threads (joinable and detached).
     * Previously this was inside the if(!detached) block, so detached
     * threads could not be cancelled (Signal(task, 0) is a no-op). */
    inf->cancel_signal = AllocSignal(-1);
    if (inf->cancel_signal == -1) {
        inf->cancel_signal_mask = SIGBREAKF_CTRL_C;
        D(("StarterFunc: %s AllocSignal cancel failed, fallback SIGBREAKF_CTRL_C\n", inf->name));
    } else {
        inf->cancel_signal_mask = 1L << inf->cancel_signal;
        D(("StarterFunc: %s allocated cancel signal %d mask 0x%lx\n", inf->name, inf->cancel_signal, (unsigned long)inf->cancel_signal_mask));
    }

    if (!inf->detached) {
        /* Allocate join signal (only needed for joinable threads) */
        inf->join_signal = AllocSignal(-1);
        if (inf->join_signal == -1) {
            inf->join_signal_mask = SIGF_PARENT;
            D(("StarterFunc: %s AllocSignal join failed, fallback SIGF_PARENT\n", inf->name));
        } else {
            inf->join_signal_mask = 1L << inf->join_signal;
            D(("StarterFunc: %s allocated join signal %d mask 0x%lx\n", inf->name, inf->join_signal, (unsigned long)inf->join_signal_mask));
        }
    }

    D(("StarterFunc: thread %s about to call start function\n", inf->name));

    // set a jump point for pthread_exit, on the stack the start function runs on
#if defined(CLIBMUT_SETJMPOUT)
    if (!inf->mutJumped) {
#else
    if (!setjmp(inf->jmp)) {
#endif
        inf->status = THREAD_STATE_RUNNING;
        D(("StarterFunc: thread %s calling start function NOW\n", inf->name));
        inf->ret = inf->start(inf->arg);
        D(("StarterFunc: thread %s start function RETURNED\n", inf->name));
    }

    /* Don't acquire thread_sem here - let pthread_join register first if it's waiting */

    D(("StarterFunc: thread %s returned from start function\n", inf->name));

    volatile int keyFound = TRUE;

    // destroy all non-NULL TLS key values
    // since the destructors can set the keys themselves, we have to do multiple iterations
    for (int j = 0; keyFound && j < PTHREAD_DESTRUCTOR_ITERATIONS; j++) {
        keyFound = FALSE;
        for (int i = 0; i < PTHREAD_KEYS_MAX; i++) {
            void *oldvalue = NULL;
            void (*destructor_func)(void *) = NULL;

            MutexObtain(tls_sem);
            if (inf->tlsvalues[i] && tlskeys[i].used && tlskeys[i].destructor) {
                D(("StarterFunc: thread %s calling destructor for key %d\n", inf->name, i));
                oldvalue = inf->tlsvalues[i];
                destructor_func = tlskeys[i].destructor;
                inf->tlsvalues[i] = NULL;
            }
            MutexRelease(tls_sem);

            /* Call destructor outside of tls_sem to avoid blocking other
             * threads that are exiting and need to run their own destructors */
            if (destructor_func) {
                destructor_func(oldvalue);
                D(("StarterFunc: thread %s destructor for key %d returned\n", inf->name, i));
                keyFound = TRUE;
            }
        }
    }

    /*  If we have timer running tasks for this thread, stop them before exit  */
    if (!IsMinListEmpty(&__clib4->tmr_real_list)) {
        uint32 currentThreadID = (uint32)FindTask(NULL);
        D(("StarterFunc: thread %s has timers, killing them\n", inf->name));
        /* Block SIGALRM signal from raise */
        sigblock(SIGALRM);
        /* Kill itimer for current thread */
        killitimer_by_thread(currentThreadID);
        D(("StarterFunc: thread %s timers killed\n", inf->name));
    }

    return 0;
}

static uint32
StarterFunc() {
#if defined(CLIBMUT_SWAPLOCAL)
    struct StackSwapStruct stack;
    volatile BOOL stackSwapped = FALSE;
#endif
	DECLARE_UTILITYBASE();

    struct Process *startedTask = (struct Process *) FindTask(NULL);
    ThreadInfo *inf = (ThreadInfo *) startedTask->pr_Task.tc_UserData;

    D(("StarterFunc: thread %s STARTING (task=%p inf=%p)\n", inf->name, startedTask, inf));

    /* Set task pointer immediately so that pthread_self() and
     * GetCurrentThreadInfo() work before the parent's pthread_create
     * has returned and assigned inf->task.  Without this, a fast child
     * can call pthread_self()/pthread_join() while inf->task is still
     * NULL, causing GetThreadId to fail or match a stale slot. */
    inf->task = startedTask;

    /* Started by another thread: no DOS child of the main process, so exit
     * waits for this process by its id. Recorded before the reply, so the
     * id is in place before pthread_create() returns. */
    if (inf->parent != threads[0].task)
        __pthread_unparented_pids[inf - threads] = startedTask->pr_ProcessID;

    // set task TLS register
    set_tls_register(inf);

    // we have to set the priority here to avoid race conditions
    SetTaskPri((struct Task *) startedTask, inf->attr.param.sched_priority);

#if defined(CLIBMUT_SETJMPOUT)
    /* the mutation: the jump point set here, on the process's own stack */
    inf->mutJumped = setjmp(inf->jmp);
    if (inf->mutJumped)
        goto swapped_back;
#endif
#if defined(CLIBMUT_SWAPLOCAL)
    /* the mutation: the structure and the flag on this frame, read across the swap */
    if (inf->attr.stackaddr != NULL && inf->attr.stacksize > 0) {
        stack.stk_Lower = inf->attr.stackaddr;
        stack.stk_Upper = (ULONG)((APTR) stack.stk_Lower) + inf->attr.stacksize;
        stack.stk_Pointer = (APTR) stack.stk_Upper;

        StackSwap(&stack);
        stackSwapped = TRUE;
    }
    ThreadBody(inf);
    if (stackSwapped)
        StackSwap(&stack);
#else
    /*
     * A caller-given stack: exactly the caller's buffer. The structure lives
     * in the ThreadInfo, not on this stack; stk_Pointer is the top rounded
     * down to 16, minus 16, with a zero word there (a PowerPC callee stores
     * its lr at 4(r1) of its caller's frame).
     */
    if (inf->attr.stackaddr != NULL && inf->attr.stacksize > 0) {
        ULONG top = (((ULONG) inf->attr.stackaddr + inf->attr.stacksize) & ~15UL) - 16;

        *(volatile ULONG *) top = 0;
        inf->swap.stk_Lower = inf->attr.stackaddr;
        inf->swap.stk_Upper = (ULONG) inf->attr.stackaddr + inf->attr.stacksize;
        inf->swap.stk_Pointer = (APTR) top;
        __clib4_swapcall(IExec, (APTR) IExec->StackSwap, &inf->swap, ThreadBody, inf);
    } else
        ThreadBody(inf);
#endif
#if defined(CLIBMUT_SETJMPOUT)
swapped_back:
#endif



    /* Free our allocated signals in our own task context (before exit).
     * AmigaOS FreeSignal operates on the calling task's signal set, so
     * these must be freed here, not from pthread_join's context.
     * Previously signals were never freed, leaking bits on every thread exit. */

    /* Close per-thread timer device if it was lazily opened */
    if (inf->timerOpen) {
        if (!CheckIO((struct IORequest *)&inf->timerIO))
            AbortIO((struct IORequest *)&inf->timerIO);
        WaitIO((struct IORequest *)&inf->timerIO);
        CloseDevice((struct IORequest *)&inf->timerIO);
        if (inf->timerPort.mp_SigBit != SIGB_TIMER_FALLBACK)
            FreeSignal(inf->timerPort.mp_SigBit);
        inf->timerOpen = FALSE;
    }

    if (inf->cancel_signal != -1 && inf->cancel_signal != SIGBREAKB_CTRL_C) {
        FreeSignal(inf->cancel_signal);
        inf->cancel_signal = -1;
        inf->cancel_signal_mask = 0;
    }
    if (inf->join_signal != -1 && inf->join_signal != SIGB_PARENT) {
        FreeSignal(inf->join_signal);
        inf->join_signal = -1;
        inf->join_signal_mask = 0;
    }
            
    /* NOW acquire thread_sem to atomically set DESTRUCT and search for joiner */
    MutexObtain(thread_sem);

    D(("StarterFunc[%s]: Acquired thread_sem for exit\n", inf->name));

    /* A thread that detached itself while ending (GLib's thread cleanup
     * detaches a GThread nobody joined) may already have a joiner waiting:
     * exit() joins every thread it saw as joinable. That joiner must still
     * be woken, and the slot left for it to clear, or it waits forever. */
    BOOL has_joiner = FALSE;
    if (inf->detached) {
        struct Node *jn;
        for (jn = (struct Node *)join_list.mlh_Head; jn->ln_Succ != NULL; jn = jn->ln_Succ) {
            ThreadInfo *j = (ThreadInfo *)((char *)jn - offsetof(ThreadInfo, join_node));
            if (j->join_thread_id == inf->thread_id)
                has_joiner = TRUE;
        }
    }

    if (!inf->detached || has_joiner) {
        // tell the parent thread that we are done
        D(("StarterFunc: thread %s not detached, looking for joiner\n", inf->name));
        inf->status = THREAD_STATE_DESTRUCT;

        /* Clear task pointer to prevent ABA false matches.
         * After the process exits, the OS may reuse the Process struct
         * memory for a newly created thread.  If this slot still held
         * the old pointer, GetThreadId / GetCurrentThreadInfo could
         * match the stale entry, returning the wrong ThreadInfo and
         * corrupting the join_list (leading to infinite-loop deadlock).
         * The joiner identifies us by thread_id, not task pointer. */
        inf->task = NULL;

        /* Find who is waiting to join with us */
        ThreadInfo *joiner = NULL;
        struct Node *node;

        D(("StarterFunc: thread %s scanning joiners list for join_id=%ld\n", inf->name, inf->thread_id));

        /* Scan the joiners list */
        for (node = (struct Node *)join_list.mlh_Head;
             node->ln_Succ != NULL;
             node = (struct Node *)node->ln_Succ) {
            joiner = (ThreadInfo *)((char *)node - offsetof(ThreadInfo, join_node));
            D(("StarterFunc: visiting joiner %s (id=%d) waiting for %d\n", joiner->name, joiner->thread_id, joiner->join_thread_id));

            /* Note: Check if thread_id matches what joiner is waiting for */
            if (joiner->join_thread_id == inf->thread_id) {
                D(("StarterFunc: thread %s found joiner (id=%d) waiting for me\n", inf->name, joiner->thread_id));

                /* Set return value in joiner's structure */
                if (inf->status == THREAD_STATE_CANCELED)
                    joiner->join_result = PTHREAD_CANCELED;
                else
                    joiner->join_result = inf->ret;

                /* Signal the joiner */
                if (joiner->join_signal_mask != 0) {
                    D(("StarterFunc: signaling joiner (task=%p) with mask=0x%lx\n", joiner->task, (unsigned long)joiner->join_signal_mask));
                    Signal((struct Task *)joiner->task, joiner->join_signal_mask);
                } else {
                    D(("StarterFunc: WARNING - joiner has no valid join signal!\n"));
                }

                /* POSIX says multiple threads joining same thread is undefined. */
                /* If we continue, we signal all waiters. */
            }
        }

        /* Note: Joinable thread exits here - pthread_join will clean up the ThreadInfo */
        /* We DO NOT remove ourselves from threads array or free resources yet */
    }

    /* Detached threads need self cleanup, unless a joiner (above) does it */
    if (inf->detached && !has_joiner) {
        _pthread_clear_threadinfo(inf);
    }
    /* NOTE: Joinable threads do NOT cleanup themselves!
     * pthread_join will do the cleanup after getting the return value.
     * This prevents race where thread clears status before join checks it.
     * Signals are already freed above, before acquiring the lock.
     */

    /* Release lock and exit - process terminates normally */
    D(("StarterFunc[%s]: Releasing thread_sem, exiting\n", inf->name));
    MutexRelease(thread_sem);

    D(("StarterFunc: thread %s exiting\n", inf->name));

	set_tls_register(NULL);

    return RETURN_OK;
}

int
pthread_create(pthread_t *thread, const pthread_attr_t *attr, void *(*start)(void *), void *arg) {
    ThreadInfo *inf;
    char name[NAMELEN] = {0};
    size_t oldlen;
    pthread_t threadnew;
    struct Task *thisTask = FindTask(NULL);
    struct DOSIFace *IDOS = _IDOS;
	BPTR fileIn  = BZERO;
	BPTR fileOut = BZERO;
	BPTR fileErr = BZERO;
	struct newThreadMessage *newThreadMessage = NULL;
	struct MsgPort *msgPort = NULL;

    if (thread == NULL || start == NULL)
        return EINVAL;

    // grab an empty thread slot and reserve it atomically
    MutexObtain(thread_sem);
    threadnew = GetThreadId(NULL);
    if (threadnew == PTHREAD_THREADS_MAX) {
        MutexRelease(thread_sem);
        return EAGAIN;
    }

    // Reserve the slot before releasing the lock to prevent race conditions
    inf = GetThreadInfo(threadnew);
    _pthread_clear_threadinfo(inf);
    inf->status = THREAD_STATE_RUNNING; // Prevents another GetThreadId(NULL) from returning this slot
    inf->thread_id = threadnew;  /* Save our pthread_t ID */
    inf->errno_value = 0;

    /* An earlier thread in this slot may still be leaving: its process id
     * must not be lost before that process is gone (see exit). */
    if (__pthread_unparented_pids[threadnew] != 0) {
        __pthread_process_gone(__pthread_unparented_pids[threadnew], 2 * TICKS_PER_SECOND);
        __pthread_unparented_pids[threadnew] = 0;
    }

    D(("pthread_create: slot %d reserved (task %p)\n", threadnew, inf->task));
    inf->start = start;
    inf->arg = arg;
    inf->parent = (struct Process *) thisTask;
    if (attr)
        inf->attr = *attr;
    else
        pthread_attr_init(&inf->attr);
    NewMinList(&inf->cleanup);
    inf->cancelstate = PTHREAD_CANCEL_ENABLE;
    inf->canceltype = PTHREAD_CANCEL_DEFERRED;
    inf->detached = inf->attr.detachstate == PTHREAD_CREATE_DETACHED;
    inf->timerOpen = FALSE;
    
    /* Signals allocated lazily in StarterFunc (thread context) */
    inf->cancel_signal = -1;
    inf->cancel_signal_mask = 0;

    msgPort = AllocSysObject(ASOT_PORT, NULL);
    if (msgPort == 0) {
        SHOWMSG("Cannot allocate message port\n");
        _pthread_clear_threadinfo(inf); // Release the reserved slot back to IDLE
        MutexRelease(thread_sem);
        return EAGAIN;
    }

	newThreadMessage = AllocSysObjectTags(ASOT_MESSAGE,
		ASOMSG_Size, sizeof(struct newThreadMessage),
		ASOMSG_ReplyPort, msgPort,
		TAG_DONE);
	if (newThreadMessage == NULL) {
		SHOWMSG("Cannot allocate message\n");
        
        FreeSysObject(ASOT_PORT, msgPort);
        msgPort = NULL;
        
        _pthread_clear_threadinfo(inf); // Release the reserved slot back to IDLE
        MutexRelease(thread_sem);
        return EAGAIN;
    }


    /* A caller-given stack is exactly the caller's buffer: no minimum raise and
     * no guard added (POSIX ignores the guard size for it). */
    if (inf->attr.stackaddr == NULL) {
        /* Check minimum stack size */
        if (inf->attr.stacksize != 0 && inf->attr.stacksize < PTHREAD_STACK_MIN)
            inf->attr.stacksize = PTHREAD_STACK_MIN;

        // Check if we have a guardsize
        if (inf->attr.guardsize > 0)
            inf->attr.stacksize += inf->attr.guardsize;
    }

    // let's trick CreateNewProc into allocating a larger buffer for the name
    snprintf(name, sizeof(name), "pthread id #%d", threadnew);
    oldlen = strlen(name);
    memset(name + oldlen, ' ', sizeof(name) - oldlen - 1);
    name[sizeof(name) - 1] = '\0';
    strncpy(inf->name, name, NAMELEN);

    /* A stream the process does not have is none for the thread either. */
    fileIn  = Input() ? DupFileHandle(Input()) : BZERO;
    fileOut = Output() ? DupFileHandle(Output()) : BZERO;
    fileErr = ErrorOutput() ? DupFileHandle(ErrorOutput()) : BZERO;
    if ((Input() && !fileIn) || (Output() && !fileOut) || (ErrorOutput() && !fileErr))
        goto out;

    // start the child thread: clib4.library starts it, as a thread of this program's thread group
    {
        struct TagItem tags[] = {
            { NP_Start,       (ULONG)StarterFunc },
            { NP_UserData,    (ULONG)inf },
            { inf->attr.stacksize == 0 ? TAG_IGNORE : NP_StackSize, (ULONG)inf->attr.stacksize },
            { NP_Name,        (ULONG)name },
            /* A DOS child of the thread that starts it: when that thread is
             * not the main process and ends first, DOS stops it in its exit
             * ("Parent process has tried to exit before all children have")
             * or the child crashes in its own exit. Only the main process
             * keeps its threads as children; exit waits for the others. */
            { NP_Child,       (ULONG)(thisTask == (struct Task *) threads[0].task) },
            { NP_Input,       (ULONG)fileIn },
            { NP_CloseInput,  TRUE },
            { NP_Output,      (ULONG)fileOut },
            { NP_CloseOutput, TRUE },
            { NP_Error,       (ULONG)fileErr },
            { NP_CloseError,  TRUE },
            { NP_EntryData,   (ULONG)newThreadMessage },
            { TAG_DONE,       0 }
        };

        /* An older library: started here, in no thread group; that library's own search still finds the thread. */
        if (library_starts_threads())
            inf->task = (struct Process *)__reap_start_thread((APTR)StarterFunc, tags);
        else
            inf->task = CreateNewProcTagList(tags);
    }

out:
    if (0 == inf->task) {
        if (fileIn)
            Close(fileIn);
        if (fileOut)
            Close(fileOut);
        if (fileErr)
            Close(fileErr);

    	if (inf->cancel_signal != -1) {
			FreeSignal(inf->cancel_signal);
			inf->cancel_signal = -1;
		}
        if (inf->join_signal != -1) {
            FreeSignal(inf->join_signal);
            inf->join_signal = -1;
        }
    	if (newThreadMessage != NULL) {
    		FreeSysObject(ASOT_MESSAGE, newThreadMessage);
    		newThreadMessage = NULL;
    	}
    	if (msgPort != NULL) {
    		FreeSysObject(ASOT_PORT, msgPort);
    		msgPort = NULL;
    	}
        _pthread_clear_threadinfo(inf); // Release the reserved slot back to IDLE
        MutexRelease(thread_sem);
        return EAGAIN;
    }

	WaitPort(msgPort);
	GetMsg(msgPort);

    *thread = threadnew;

	FreeSysObject(ASOT_MESSAGE, newThreadMessage);
	FreeSysObject(ASOT_PORT, msgPort);
	newThreadMessage = NULL;
	msgPort = NULL;

    MutexRelease(thread_sem);

    return OK;
}
