/*
 * $Id: stdlib_main.c,v 2.00 2023-05-17 14:09:00 clib4devs Exp $
*/

#ifndef EXEC_EXECBASE_H
#include <exec/execbase.h>
#endif /* EXEC_EXECBASE_H */

#include <setjmp.h>
#include <string.h>
#include <ctype.h>

#ifndef _STDLIB_HEADERS_H
#include "stdlib_headers.h"
#endif /* _STDLIB_HEADERS_H */

#ifndef _STDIO_HEADERS_H
#include "stdio_headers.h"
#endif /* _STDIO_HEADERS_H */

#ifndef _UNISTD_HEADERS_H
#include "unistd_headers.h"
#endif /* _UNISTD_HEADERS_H */

#ifndef _SHM_HEADERS_H
#include "shm_headers.h"
#endif /* _SHM_HEADERS_H */

#ifndef _TIME_HEADERS_H
#include "time_headers.h"
#endif /* _TIME_HEADERS_H */

#ifndef _SOCKET_HEADERS_H
#include "socket_headers.h"
#endif /* _SOCKET_HEADERS_H */

#ifndef _MMAP_INTERNAL_H
#include "mmap_internal.h"
#endif /* _MMAP_INTERNAL_H */

#include <proto/elf.h>

#include "../shared_library/clib4.h"
#include "uuid.h"

extern int main(int arg_c, char **arg_v);
static void shared_obj_init(struct _clib4 *__clib4, BOOL init);

/*
 * The ELF handle of the program that runs now. GPSLF_SEG would find the program that the process
 * was made for, also when that one has started another one with RunCommand().
 */
static Elf32_Handle
running_program(void) {
    BPTR segment_list = GetProcSegList(NULL, GPSLF_RUN);
    Elf32_Handle handle = (Elf32_Handle) NULL;

    if (segment_list != BZERO) {
        if (GetSegListInfoTags(segment_list, GSLI_ElfHandle, &handle, TAG_DONE) != 1) {
            SHOWMSG("GetSegListInfoTags fail!");
            handle = NULL;
        }
    } else {
        SHOWMSG("GetProcSegList return ZERO!");
    }

    return handle;
}

static void
shared_obj_init(struct _clib4 *__clib4, BOOL init) {
    ENTER();

    struct ElfIFace *IElf = __clib4->IElf;
    Elf32_Handle hSelf = running_program();

    if (hSelf != NULL) {
        /* Trigger the constructors, etc. in the shared objects linked to this binary. */
        InitSHLibs(hSelf, init);
    } else {
        SHOWMSG("hSelf == NULL!");
    }

    LEAVE();
}

static void
_start_ctors(void (*__CTOR_LIST__[])(void)) {
    int i = 0;

    while (__CTOR_LIST__[i + 1]) {
        i++;
    }
    SHOWVALUE(i);
    while (i > 0) {
        D(("Calling ctor %ld", i));
        __CTOR_LIST__[i--]();
    }
}

static void
_end_ctors(void (*__DTOR_LIST__[])(void)) {
    int i = 1;

    while (__DTOR_LIST__[i]) {
        D(("Calling dtor %ld", i));
        __DTOR_LIST__[i++]();
    }
}

static int
call_main(
        char *argstr,
        int arglen,
        int (*start_main)(int, char **, char **),
        void (*__EXT_CTOR_LIST__[])(void),
        void (*__EXT_DTOR_LIST__[])(void),
        struct _clib4 *__clib4) {
    volatile LONG saved_io_err;

    ENTER();
    
    /* Mark that call_main() is being executed (normal executable, not -nostartfiles) */
    __clib4->__call_main_executed = TRUE;
    
    /* This plants the return buffer for _exit(). */
    if (setjmp(__clib4->__exit_jmp_buf) != 0) {
        D(("Back from longjmp"));
        goto out;
    }
    __clib4->__exit_jmp_buf_valid = TRUE;

    /*
     * Open a permanent libc.so anchor before any shared-object initialisation
     * or user code runs.  This ensures the ELF loader reference count for
     * libc.so never drops to zero while the process is alive.  Without this,
     * user code (e.g. JS ctypes) can call dlclose() on its own libc handle
     * and unload libc.so; when _end_ctors() later walks the DTOR list, any
     * function pointer into the now-unmapped libc.so causes a DSI crash.
     *
     * This DLOpen is safe here: clib4 is fully initialised at this point
     * (__fully_initialized == TRUE, pr_UID set), so a re-entrant libOpen()
     * triggered by loading libc.so takes the early-return path and does not
     * recurse.
     *
     * The anchor is released after _end_ctors() has finished, before
     * shared_obj_init(FALSE) runs.
     */
    if (__clib4->__dl_root_handle != NULL && __clib4->__dl_libc_anchor == NULL) {
        struct ElfIFace *IElf = __clib4->IElf;
        static const char * const libc_anchor_paths[] = {
            "PROGDIR:SObjs/libc.so",
            NULL
        };
        for (int _i = 0; libc_anchor_paths[_i] != NULL; _i++) {
            __clib4->__dl_libc_anchor = DLOpen(__clib4->__dl_root_handle,
                                               libc_anchor_paths[_i], 0);
            if (__clib4->__dl_libc_anchor != NULL)
                break;
        }
        D(("call_main: __dl_libc_anchor = %p", __clib4->__dl_libc_anchor));
    }

    SHOWMSG("Initialize shared objects");
    shared_obj_init(__clib4, TRUE);

    SHOWMSG("Now invoking constructors");
    /* Go through the constructor list */
    _start_ctors(__EXT_CTOR_LIST__);
    SHOWMSG("Constructors executed correctly. Calling start_main()");

    D(("Call start_main with %ld parameters", __clib4->__argc));
    /* After all these preparations, get this show on the road... */
    exit(start_main(__clib4->__argc, __clib4->__argv, __clib4->__environment));
    SHOWMSG("Done. Exit from start_main()");

out:
    /* Save the current IoErr() value in case it is needed later. */
    saved_io_err = IoErr();

    /* From this point on, don't worry about ^C checking any more. */
    __clib4->__check_abort_enabled = FALSE;

    SHOWMSG("Flush all files");
    /* Dump all currently unwritten data, especially to the console. */
    __flush_all_files(__clib4, -1);

    /* If one of the destructors drops into exit(), either directly
       or through a failed assert() call, processing will resume with
       the next following destructor. */
    (void) setjmp(__clib4->__exit_jmp_buf);
    SHOWMSG("Called setjmp(__clib4->__exit_jmp_buf)");

    /* Go through the destructor list */
    SHOWMSG("invoking external destructors in reverse order");
    _end_ctors(__EXT_DTOR_LIST__);

    /* Release any mmap() allocations that the program did not munmap()
     * explicitly.  Must run after all destructors have finished (dtors
     * may still hold live mappings) but before shared_obj_init(FALSE)
     * unloads shared libraries.                                         */
    __mmap_cleanup_all();

    /* Release the libc.so anchor now that all process dtors have run.
     * Must happen before shared_obj_init(FALSE) which calls InitSHLibs(FALSE). */
    if (__clib4->__dl_libc_anchor != NULL) {
        struct ElfIFace *IElf = __clib4->IElf;
        SHOWMSG("Releasing __dl_libc_anchor");
        DLClose(__clib4->__dl_root_handle, __clib4->__dl_libc_anchor);
        __clib4->__dl_libc_anchor = NULL;
    }

    SHOWMSG("Close shared objects");
    shared_obj_init(__clib4, FALSE);

    SHOWMSG("done.");

    /* Restore the IoErr() value before we return. */
    SetIoErr(saved_io_err);

    RETURN(__clib4->__exit_value);
    return __clib4->__exit_value;
}

/*
 * A program that runs another one in its own process, with RunCommand() as execve() does,
 * shares its context with it: libOpen() finds the context in pr_UID and uses it again. The new
 * program puts its own exit point, arguments, functions and so on where the old one has its
 * own, and takes them away at its end. The old one still has to end after that, so this keeps
 * what it needs.
 */
struct outer_program {
    jmp_buf exit_jmp_buf;
    BOOL exit_jmp_buf_valid;
    int exit_requested;
    BOOL call_main_executed;
    BOOL check_abort_enabled;
    /* The arguments and the name */
    struct WBStartup *WBenchMsg;
    char *progname;
    BOOL free_program_name;
    unsigned char *command_line_ptr;
    void *nti_argv0;
    char **argv;
    int argc;
    /* Functions that are part of the program */
    struct MinList exit_trap_list;
    BOOL atexit_blocked;
    signal_handler_t signal_handler_table[NSIG];
    struct sigaction action_array[NSIG];
    int signals_blocked;
    int local_signals_blocked;
    void (*thread_exit_hook)(void);
    int (*thread_cancel_pending_hook)(void);
    void (*thread_testcancel_hook)(void);
    int *(*thread_errno_hook)(void);
    uint64 (*cpu_threads_hook)(void);
    int (*thread_wait_hook)(int op);
    /* What call_main() releases at the end, and the translations, which are mmap()ed files */
    struct mmap_record *mmap_records;
    struct mofile_s *g_mofile;
    void *dl_libc_anchor;
    /* dlopen() needs the handle of the program that calls it */
    void *dl_root_handle;
};

static void
move_exit_traps(struct MinList *from, struct MinList *to) {
    struct Node *node;

    NewMinList(to);
    if (from->mlh_Head != NULL) {
        while ((node = RemHead((struct List *) from)) != NULL)
            AddTail((struct List *) to, node);
    }
}

/* Keep what the outer program needs, and give the new one a clean start. */
static struct outer_program *
outer_program_save(struct _clib4 *__clib4) {
    struct outer_program *op = AllocVecTags(sizeof(*op), AVT_Type, MEMF_SHARED, TAG_DONE);
    struct ElfIFace *IElf = __clib4->IElf;
    Elf32_Handle handle;
    int i;

    if (op == NULL)
        return NULL;

    memcpy(&op->exit_jmp_buf, &__clib4->__exit_jmp_buf, sizeof(op->exit_jmp_buf));
    op->exit_jmp_buf_valid = __clib4->__exit_jmp_buf_valid;
    op->exit_requested = __clib4->__exit_requested;
    op->call_main_executed = __clib4->__call_main_executed;
    op->check_abort_enabled = __clib4->__check_abort_enabled;
    __clib4->__exit_jmp_buf_valid = FALSE;
    __clib4->__check_abort_enabled = FALSE;

    op->WBenchMsg = __clib4->__WBenchMsg;
    op->progname = __clib4->__progname;
    op->free_program_name = __clib4->free_program_name;
    op->command_line_ptr = __clib4->__command_line_ptr;
    op->nti_argv0 = __clib4->nti_argv0;
    op->argv = __clib4->__argv;
    op->argc = __clib4->__argc;
    __clib4->__progname = NULL;
    __clib4->__command_line_ptr = NULL;
    __clib4->nti_argv0 = NULL;
    __clib4->__argv = NULL;

    move_exit_traps(&__clib4->exit_trap_list, &op->exit_trap_list);
    op->atexit_blocked = __clib4->atexit_blocked;
    __clib4->atexit_blocked = FALSE;

    /* As exec() does it: a signal that is ignored stays so, one with a handler gets its default
     * action, as the handler is part of the old program. */
    memcpy(op->signal_handler_table, __clib4->__signal_handler_table, sizeof(op->signal_handler_table));
    memcpy(op->action_array, __clib4->action_array, sizeof(op->action_array));
    for (i = 0; i < NSIG; i++) {
        if (__clib4->__signal_handler_table[i] != SIG_IGN)
            __clib4->__signal_handler_table[i] = SIG_DFL;
    }
    memset(__clib4->action_array, 0, sizeof(__clib4->action_array));
    op->signals_blocked = __clib4->__signals_blocked;
    op->local_signals_blocked = __clib4->local_signals_blocked;

    /* The outer program's threads go on, so these stay until the new one sets its own. */
    op->thread_exit_hook = __clib4->__thread_exit_hook;
    op->thread_cancel_pending_hook = __clib4->__thread_cancel_pending_hook;
    op->thread_testcancel_hook = __clib4->__thread_testcancel_hook;
    op->thread_errno_hook = __clib4->__thread_errno_hook;
    op->cpu_threads_hook = __clib4->__cpu_threads_hook;
    op->thread_wait_hook = __clib4->__thread_wait_hook;

    op->g_mofile = __clib4->g_mofile;
    __memory_lock(__clib4);
    op->mmap_records = __mmap_records;
    __mmap_records = NULL;
    __memory_unlock(__clib4);

    op->dl_libc_anchor = __clib4->__dl_libc_anchor;
    __clib4->__dl_libc_anchor = NULL;
    op->dl_root_handle = __clib4->__dl_root_handle;
    handle = IElf != NULL ? running_program() : NULL;
    __clib4->__dl_root_handle = handle != NULL ? OpenElfTags(OET_ElfHandle, handle, TAG_DONE) : NULL;

    return op;
}

/* The new program has ended: the outer one goes on as before. */
static void
outer_program_restore(struct _clib4 *__clib4, struct outer_program *op) {
    struct ElfIFace *IElf = __clib4->IElf;
    struct mmap_record **last = &op->mmap_records;

    memcpy(&__clib4->__exit_jmp_buf, &op->exit_jmp_buf, sizeof(op->exit_jmp_buf));
    __clib4->__exit_jmp_buf_valid = op->exit_jmp_buf_valid;
    __clib4->__exit_requested = op->exit_requested;
    __clib4->__call_main_executed = op->call_main_executed;
    __clib4->__check_abort_enabled = op->check_abort_enabled;

    __clib4->__WBenchMsg = op->WBenchMsg;
    __clib4->__progname = op->progname;
    __clib4->free_program_name = op->free_program_name;
    __clib4->__command_line_ptr = op->command_line_ptr;
    __clib4->nti_argv0 = op->nti_argv0;
    __clib4->__argv = op->argv;
    __clib4->__argc = op->argc;

    move_exit_traps(&op->exit_trap_list, &__clib4->exit_trap_list);
    __clib4->atexit_blocked = op->atexit_blocked;
    /* No signal in between: a handler and its action belong together. */
    __clib4->__signals_blocked = ~0;
    memcpy(__clib4->action_array, op->action_array, sizeof(op->action_array));
    memcpy(__clib4->__signal_handler_table, op->signal_handler_table, sizeof(op->signal_handler_table));
    __clib4->__signals_blocked = op->signals_blocked;
    __clib4->local_signals_blocked = op->local_signals_blocked;
    __clib4->__thread_exit_hook = op->thread_exit_hook;
    __clib4->__thread_cancel_pending_hook = op->thread_cancel_pending_hook;
    __clib4->__thread_testcancel_hook = op->thread_testcancel_hook;
    __clib4->__thread_errno_hook = op->thread_errno_hook;
    __clib4->__cpu_threads_hook = op->cpu_threads_hook;
    __clib4->__thread_wait_hook = op->thread_wait_hook;

    /* A thread of the outer program may have mapped something just now. */
    __memory_lock(__clib4);
    while (*last != NULL)
        last = &(*last)->next;
    *last = __mmap_records;
    __mmap_records = op->mmap_records;
    __memory_unlock(__clib4);
    __clib4->g_mofile = op->g_mofile;

    __clib4->__dl_libc_anchor = op->dl_libc_anchor;
    if (__clib4->__dl_root_handle != NULL)
        CloseElfTags(__clib4->__dl_root_handle, CET_ReClose, TRUE, TAG_DONE);
    __clib4->__dl_root_handle = op->dl_root_handle;

    FreeVec(op);
}

int
_main(
        char *argstr,
        int arglen,
        int (*start_main)(int, char **, char **),
        void (*__EXT_CTOR_LIST__[])(void),
        void (*__EXT_DTOR_LIST__[])(void),
        struct WBStartup *sms
    ) {
    struct Process *me;
    APTR oldClib4Data;
    int rc = RETURN_FAIL;
    struct outer_program *outer = NULL;
    struct _clib4 *__clib4 = __CLIB4;

    /* Is another program still running in this process, with the same context? */
    if (__clib4->__lib_open_count > 1) {
        outer = outer_program_save(__clib4);
        if (outer == NULL) {
            SHOWMSG("cannot keep the state of the outer program");
            return rc;
        }
    }

    /* Store old Clib4Data */
    me = (struct Process *) FindTask(NULL);
    oldClib4Data = (APTR) me->pr_UID;

    __clib4->__WBenchMsg = sms;

    SHOWMSG("stdlib_program_name_init");
    if (!stdlib_program_name_init()) {
        SHOWMSG("cannot initialize stdlib_program_name_init");
	    goto out;
	}

    SHOWMSG("__clib4->__WBenchMsg");
    /* If we were invoked from Workbench, set up the standard I/O streams. */
    if (__clib4->__WBenchMsg != NULL) {
        SHOWMSG("set up the standard I/O streams");
        if (wb_file_init(__clib4) < 0) {
            goto out;
        }
    }

    SHOWMSG("arg_init");
    if (!arg_init()) {
        SHOWMSG("cannot initialize arg_init");
	    goto out;
	}

    /* We can enable check abort now */
    __clib4->__check_abort_enabled = TRUE;

    /* At this point exe is fully initialized */
    __clib4->__fully_initialized = TRUE;

    SHOWMSG("Call Main");
    /* We have enough room to make the call or just don't care. */
    rc = call_main(argstr, arglen, start_main, __EXT_CTOR_LIST__, __EXT_DTOR_LIST__, __clib4);

    /* Restore old Clib4Data */
    me->pr_UID = (uint32) oldClib4Data;

out:

    SHOWMSG("arg_exit");
    arg_exit();

    SHOWMSG("stdlib_program_name_exit");
    stdlib_program_name_exit();

    SHOWMSG("workbench_exit");
    workbench_exit();

    if (outer != NULL) {
        outer_program_restore(__clib4, outer);

        /* To the outer program, -1 from RunCommand() means that this one has not run. */
        if (rc == -1)
            rc = 255;
    }

    if (sms) {
        Forbid();
        ReplyMsg(&sms->sm_Message);
    }

    SHOWMSG("Exit from _main");

    return rc;
}
