/*
 * $Id: stdio_fdhookentry.c,v 1.38 2024-06-11 17:12:23 clib4devs Exp $
*/

#ifndef _STDIO_HEADERS_H
#include "stdio_headers.h"
#endif /* _STDIO_HEADERS_H */

#ifdef ARIAOS4
#include "../shared_library/reap.h"
#endif

// #ifndef _STDIO_PROTOS_H
#include "stdio_protos.h"
// #endif /* _STDIO_PROTOS_H */

#ifndef _UNISTD_HEADERS_H
#include "unistd_headers.h"
#endif /* _UNISTD_HEADERS_H */

#ifndef _STDLIB_MEMORY_H
#include "stdlib_memory.h"
#endif /* _STDLIB_MEMORY_H */

#ifndef _SOCKET_HEADERS_H
#include "socket_headers.h"
#endif /* _SOCKET_HEADERS_H */

#include <strings.h>

#include "clib4.h"
#include <limits.h>

/*
 * A read of a console does not come back until a line has been finished, and the
 * break signal does not end it. So the console is asked, in short slices, whether
 * a read would be answered, with a break looked at between them. A handler that
 * fails the request (a second result that is not zero) gets the plain read, and so
 * does one that is not a console: its WaitForChar can answer no for ever, or take
 * the line it reports. A console says it is one when asked what it is.
 */
#define CONSOLE_BREAK_POLL_US 100000

static BOOL __stream_is_console(BPTR file) {
    struct FileHandle *fh = (struct FileHandle *) BADDR(file);
    struct InfoData id __attribute__((aligned(4)));

    id.id_DiskType = 0;
    if (fh->fh_MsgPort == NULL ||
        !(IDOS->DoPkt)(fh->fh_MsgPort, ACTION_HANDLER_INFO, (int32) MKBADDR(&id), 0, 0, 0, 0))
        return FALSE;

    return id.id_DiskType == ID_CON || id.id_DiskType == ID_RAWCON;
}

static void __wait_console_input(struct _clib4 *__clib4, struct fd *fd, BPTR file) {
    if (!__stream_is_console(file))
        return;

    while (__clib4->__check_abort_enabled) {
        /* A break can end the program here: it closes the descriptors on its way. */
        __fd_unlock(fd);
        __check_abort_f(__clib4);
        __fd_lock(fd);

        if (__resolve_fd_file(fd) != file)
            break;

        SetIoErr(0);
        if (WaitForChar(file, CONSOLE_BREAK_POLL_US) != DOSFALSE || IoErr() != 0)
            break;
    }
}

/* A blocking write to a pipe. A PIPE: handle in blocking mode waits inside
 * the handler until the reader makes room, where no signal can reach it.
 * So the handle writes in non-blocking mode here, taking what fits, and
 * waits between tries. A caught signal (^C included) ends the wait: with
 * the number of bytes written so far, or with EINTR if there are none.
 * Returns EOF with IoErr() set for any other failure, and EOF with
 * *error = EINTR when interrupted.
 *
 * POSIX: a write of up to PIPE_BUF bytes is not split: it waits until all of
 * it fits. That needs to know how much the pipe holds, which this process
 * can tell only for a pipe made by pipe() or pipe2() whose read end it has
 * (pipe_id != 0): the PIPE: handler reports the bytes held as the read
 * end's file size. */
/* Whether a blocking pipe wait has to end: a handler without SA_RESTART
 * has run since it began (on the timer process, for SIGALRM), or a ^C, a
 * kill() or an exit() on another thread is pending. Acts on none of them:
 * the wait runs with the descriptor's lock held, which the signal's action
 * (the exit path closes every descriptor) or a handler may need. The hook
 * acts on them with __check_abort_f() after it has let go of the lock
 * (__fd_hook_entry()). */
static BOOL
pipe_wait_interrupted(struct _clib4 *__clib4, uint32_t interrupting) {
    BOOL main_task = ((struct Task *) __clib4->self == FindTask(NULL));

    if (__clib4->__signals_interrupting != interrupting)
        return TRUE;
    if (main_task && (__clib4->__exit_requested || __clib4->__kill_pending != 0))
        return TRUE;
    if (__clib4->__check_abort_enabled && (SetSignal(0, 0) & __clib4->__break_signal_mask) != 0)
        return TRUE;

    return FALSE;
}

/* The bytes the pipe holds, -1 if this process cannot tell, -2 if the stdio
 * lock is taken now. The writer holds its descriptor's lock, and close(),
 * fflush() and others take the stdio lock first and a descriptor's lock
 * after it: so this only tries the stdio lock, and the writer waits a tick
 * and asks again when it is taken. */
static int64_t
pipe_bytes_held(struct _clib4 *__clib4, uint32 pipe_id) {
    int64_t held = -1;
    int i;

    if (pipe_id == 0)
        return -1;

    if (__clib4->stdio_lock != NULL && !AttemptSemaphore(__clib4->stdio_lock))
        return -2;

    for (i = 0; i < __clib4->__num_fd; i++) {
        struct fd *other = __clib4->__fd[i];

        if (other == NULL || FLAG_IS_CLEAR(other->fd_Flags, FDF_IN_USE))
            continue;
        if (other->fd_Original != NULL)
            other = other->fd_Original;
        if (other->fd_PipeId == pipe_id && other->fd_File != BZERO &&
            FLAG_IS_SET(other->fd_Flags, FDF_READ) && FLAG_IS_CLEAR(other->fd_Flags, FDF_WRITE)) {
            struct ExamineData *exd = ExamineObjectTags(EX_FileHandleInput, other->fd_File, TAG_DONE);

            if (exd != NULL) {
                held = (int64_t) exd->FileSize;
                FreeDosObject(DOS_EXAMINEDATA, exd);
            }
            break;
        }
    }

    if (__clib4->stdio_lock != NULL)
        ReleaseSemaphore(__clib4->stdio_lock);

    return held;
}

/* After this many ticks of a stdio lock held by another thread, a write of
 * up to PIPE_BUF bytes stops waiting to know how much the pipe holds and
 * writes what fits. */
#define PIPE_HELD_BUSY_TICKS 50

static int64_t
write_blocking_pipe(struct _clib4 *__clib4, BPTR file, const char *data, LONG size, uint32 pipe_id,
                    uint32_t interrupting, int *error, BOOL *interrupted) {
    int busy_ticks = 0;
    int64_t done = 0;
    LONG n;
    int32 r;

    r = SetBlockingMode(file, SBM_NON_BLOCKING);
    if (r == 0 || r == -1)
        return Write(file, (APTR) data, size);

    while (done < size) {
        BOOL fits = TRUE;

        if (done == 0 && size <= PIPE_BUF) {
            int64_t held = pipe_bytes_held(__clib4, pipe_id);

            if (held >= 0)
                fits = (BOOL) (PIPE_CAPACITY - held >= (int64_t) size);
            else if (held == -2 && busy_ticks++ < PIPE_HELD_BUSY_TICKS)
                fits = FALSE;
        }

        if (fits) {
            n = Write(file, (APTR) (data + done), size - done);
            if (n > 0) {
                done += n;
                continue;
            }
        } else {
            n = -1;
            SetIoErr(ERROR_WOULD_BLOCK);
        }

        if (n < 0 && IoErr() != ERROR_WOULD_BLOCK) {
            LONG ioerr = IoErr();

            SetBlockingMode(file, SBM_BLOCKING);
            if (done > 0)
                return done;
            SetIoErr(ioerr);
            return EOF;
        }

        /* Full: wait a tick for the reader */
        Delay(1);

        if (pipe_wait_interrupted(__clib4, interrupting)) {
            (*interrupted) = TRUE;
            if (done == 0) {
                (*error) = EINTR;
                done = EOF;
            }
            break;
        }
    }

    SetBlockingMode(file, SBM_BLOCKING);

    return done;
}

static int64_t
fd_hook_once(struct _clib4 *__clib4, struct fd *fd, struct file_action_message *fam,
             uint32_t interrupting, BOOL *interrupted) {
    struct ExamineData *exd = NULL;
    BOOL fib_is_valid = FALSE;
    struct FileHandle *fh;
    int64_t current_position = 0;
    int64_t new_position = 0;
    int64_t file_size = 0;
    int new_mode;
    int64_t result = EOF;
    BOOL is_aliased;
    BOOL is_stdio = FALSE;
    BOOL is_nil = FALSE;
    BOOL fd_locked = FALSE;
    struct Clib4Resource *append_lock_res = NULL;
    BPTR file;

    __check_abort_f(__clib4);

    ENTER();
	SHOWMSG("fd_hook_entry");
    assert(fam != NULL && fd != NULL);

    /* Careful: file_action_close has to monkey with the file descriptor
                table and therefore needs to obtain the stdio lock before
                it locks this particular descriptor entry. */
    if (fam->fam_Action == file_action_close) {
        __stdio_lock(__clib4);
    }

	SHOWMSG("locking fd");
    __fd_lock(fd);
    fd_locked = TRUE;

    file = __resolve_fd_file(fd);
    if (file == BZERO) {
        SHOWMSG("file is closed");

        fam->fam_Error = EBADF;
        goto out;
    }
	D(("fam->fam_Action=%ld", fam->fam_Action));
    switch (fam->fam_Action) {
        case file_action_read:

            SHOWMSG("file_action_read");

            assert(fam->fam_Data != NULL);
            assert(fam->fam_Size > 0);

            if (!FLAG_IS_SET(fd->fd_Flags, FDF_IS_DIRECTORY) && !FLAG_IS_SET(fd->fd_Flags, FDF_PATH_ONLY)) {
                D(("read %ld bytes from position %ld to 0x%08lx", fam->fam_Size, GetFilePosition(file), fam->fam_Data));

                if (FLAG_IS_SET(fd->fd_Flags, FDF_STDIN_READ_MARK)) {
                    CLEAR_FLAG(fd->fd_Flags, FDF_STDIN_READ_MARK);
                    fam->fam_Error = EAGAIN;
                    result = EOF;
                    goto out;
                }

                /*
                 * PIPE: dedicated read path for POSIX-like blocking/non-blocking
                 * behavior.  On AmigaOS PIPE: device:
                 *   Read() > 0  — data received
                 *   Read() == 0 — true EOF (all write-ends have been closed)
                 *   Read() < 0  — no data available yet (transient)
                 */
                if (FLAG_IS_SET(fd->fd_Flags, FDF_PIPE)) {
                    if (FLAG_IS_SET(fd->fd_Flags, FDF_NON_BLOCKING)) {
                        /* Non-blocking: one shot. */
                        result = (int64_t) Read(file, (APTR)fam->fam_Data, (LONG)fam->fam_Size);
                        D(("PIPE non-blocking read: result=%ld", (long)result));
                        if (result < 0) {
                            /*
                             * -1 with ERROR_WOULD_BLOCK: no data yet, a writer is still
                             * there (it can be a child process, holding a handle we
                             * cannot see). -1 with ERROR_BROKEN_PIPE: empty and every
                             * writer has closed, which a non-blocking PIPE: reports
                             * this way instead of Read() == 0: end-of-file.
                             */
                            if (IoErr() == ERROR_BROKEN_PIPE) {
                                result = 0;
                            } else {
                                fam->fam_Error = EAGAIN;
                                result = EOF;
                            }
                        }
                        /* result == 0: true EOF (write-end closed) — leave as-is */
                    } else {
                        /* Blocking: loop with 50 ms WaitForChar until data or EOF,
                           or until a signal is caught (^C included). A PIPE: handle
                           in blocking mode waits inside the handler for data, where
                           no signal reaches it, so the handle reads in non-blocking
                           mode here and is put back afterwards. */
                        int32 mode = SetBlockingMode(file, SBM_NON_BLOCKING);
                        BOOL restore_mode = (mode != 0 && mode != -1);

                        while (1) {
                            result = (int64_t) Read(file, (APTR)fam->fam_Data, (LONG)fam->fam_Size);
                            D(("PIPE blocking read: result=%ld", (long)result));
                            if (result >= 0) break;   /* data (>0) or EOF (==0) */
                            /* End-of-file was reported once already: it stays so */
                            if (IoErr() == ERROR_BROKEN_PIPE) {
                                result = 0;
                                break;
                            }
                            /* result < 0: no data yet — wait 50 ms then retry */
                            WaitForChar(file, 50000);

                            if (pipe_wait_interrupted(__clib4, interrupting)) {
                                (*interrupted) = TRUE;
                                fam->fam_Error = EINTR;
                                result = EOF;
                                break;
                            }
                        }

                        if (restore_mode)
                            SetBlockingMode(file, SBM_BLOCKING);
                    }
                    goto out;
                }

                if (FLAG_IS_SET(fd->fd_Flags, FDF_IS_INTERACTIVE) && FLAG_IS_CLEAR(fd->fd_Flags, FDF_NON_BLOCKING)) {
                    __wait_console_input(__clib4, fd, file);
                    file = __resolve_fd_file(fd);
                    if (file == BZERO) {
                        fam->fam_Error = EBADF;
                        goto out;
                    }
                }

                result = (int64_t) Read(file, (APTR)fam->fam_Data, (LONG)fam->fam_Size);

                if (result == EOF) {
                    LONG ioerr = IoErr();
                    D(("fdhook READ fail: file=%ld size=%ld flags=0x%lx ioerr=%ld\n",
                       (long)file, (long)fam->fam_Size, (unsigned long)fd->fd_Flags, (long)ioerr));
                    fam->fam_Error = __translate_io_error_to_errno(ioerr);
                    goto out;
                }

                fd->fd_Position += result;

                /*
                 * ICRNL: Translate CR (0x0D) → LF (0x0A) for interactive consoles
                 * that are NOT under termios control.  On Unix, the terminal driver
                 * performs this translation by default (the ICRNL flag in c_iflag).
                 * AmigaOS's console handler does this internally in cooked mode,
                 * but in RAW mode Enter sends '\r' which breaks fgets() and other
                 * line-oriented readers that look for '\n'.  Performing the
                 * translation here makes the behaviour consistent regardless of
                 * console mode and matches POSIX semantics.
                 *
                 * When termios IS active (FDF_TERMIOS), the termios console hook
                 * has its own ICRNL handling, so we must not double-translate.
                 */
                if (FLAG_IS_SET(fd->fd_Flags, FDF_IS_INTERACTIVE) &&
                    FLAG_IS_CLEAR(fd->fd_Flags, FDF_TERMIOS) && result > 0) {
                    char *data = fam->fam_Data;
                    int64_t i;
                    for (i = 0; i < result; i++) {
                        if (data[i] == '\r')
                            data[i] = '\n';
                    }
                }

                /* If we are reading char by char from STDIN used like a SOCKET and
                 * we get a CR we need to mark it as EOF for the next read call
                 */

                if (FLAG_IS_SET(fd->fd_Flags, FDF_STDIN_AS_SOCKET) && result > 0) {
                    if (fam->fam_Data[result - 1] == 13 || fam->fam_Data[result - 1] == 10) {
                        SET_FLAG(fd->fd_Flags, FDF_STDIN_READ_MARK);
                    }
                }
            } else {
                fam->fam_Error = EBADF;
            }

            break;

        case file_action_write:

            SHOWMSG("file_action_write");

            assert(fam->fam_Data != NULL);
            assert(fam->fam_Size > 0);

            if (!FLAG_IS_SET(fd->fd_Flags, FDF_IS_DIRECTORY) && !FLAG_IS_SET(fd->fd_Flags, FDF_PATH_ONLY)) {
                if (FLAG_IS_SET(fd->fd_Flags, FDF_APPEND)) {
                    SHOWMSG("appending data");

                    /* No other append to a file may come between the seek
                       and the write, from this program or another one */
                    if (FLAG_IS_CLEAR(fd->fd_Flags, FDF_PIPE | FDF_IS_SOCKET | FDF_IS_INTERACTIVE)) {
                        append_lock_res = (struct Clib4Resource *) OpenResource(RESOURCE_NAME);
                        if (append_lock_res != NULL)
                            ObtainSemaphore(&append_lock_res->appendLock);
                    }

                    /* Make sure that if we get a value of -1 out of Seek() to check whether this was an error or a numeric overflow. */
                    int64_t position = ChangeFilePosition(file, 0, OFFSET_END);
                    if (position != CHANGE_FILE_ERROR) {
                        if (FLAG_IS_SET(fd->fd_Flags, FDF_CACHE_POSITION)) {
                            fd->fd_Position = GetFilePosition(file);
                            if (fd->fd_Position == GETPOSITION_ERROR) {
                                D(("seek to end of file failed; ioerr=%ld", IoErr()));

                                fam->fam_Error = __translate_io_error_to_errno(IoErr());
                                goto out;
                            }
                        }
                    } else {
                        D(("seek to end of file failed; ioerr=%ld", IoErr()));

                        fam->fam_Error = __translate_io_error_to_errno(IoErr());
                        goto out;
                    }
                }

                D(("write %ld bytes to position %ld from 0x%08lx", fam->fam_Size, GetFilePosition(file), fam->fam_Data));

                if (FLAG_IS_SET(fd->fd_Flags, FDF_PIPE) && FLAG_IS_CLEAR(fd->fd_Flags, FDF_NON_BLOCKING)) {
                    int error = 0;

                    result = write_blocking_pipe(__clib4, file, fam->fam_Data, fam->fam_Size,
                                                 (fd->fd_Original != NULL ? fd->fd_Original : fd)->fd_PipeId,
                                                 interrupting, &error, interrupted);
                    if (result == EOF && error != 0) {
                        fam->fam_Error = error;
                        goto out;
                    }
                } else {
                    result = Write(file, fam->fam_Data, fam->fam_Size);
                }

                if (append_lock_res != NULL) {
                    ReleaseSemaphore(&append_lock_res->appendLock);
                    append_lock_res = NULL;
                }

                if (result == EOF) {
                    LONG ioerr = IoErr();
                    D(("write failed ioerr=%ld", ioerr));

                    /*
                     * PIPE: If the other side exists, treat failures as would-block
                     * rather than mapping to generic EIO.
                     */
                    if (FLAG_IS_SET(fd->fd_Flags, FDF_PIPE)) {
                        int other_side_fd = (int)(uintptr_t)fd->fd_UserData;
                        struct fd *other_fd = NULL;
                        if (other_side_fd > 0)
                            other_fd = __get_file_descriptor(__clib4, other_side_fd);
                        /* A full non-blocking pipe says so, wherever its reader is */
                        if (ioerr == ERROR_WOULD_BLOCK || other_fd != NULL)
                            fam->fam_Error = EAGAIN;
                        else
                            fam->fam_Error = EPIPE;
                        goto out;
                    }

                    if (FLAG_IS_SET(fd->fd_Flags, FDF_PIPE) && (ioerr == 0 || ioerr == ERROR_WOULD_BLOCK)) {
                        SHOWMSG("PIPE write would-block/unknown, checking other side");
                        int other_side_fd = (int)(uintptr_t)fd->fd_UserData;
                        struct fd *other_fd = NULL;
                        if (other_side_fd > 0)
                            other_fd = __get_file_descriptor(__clib4, other_side_fd);
                        if (other_fd != NULL)
                            fam->fam_Error = EAGAIN;
                        else
                            fam->fam_Error = EPIPE;
                    } else if (FLAG_IS_CLEAR(fd->fd_Flags, FDF_PIPE) ||
                               (FLAG_IS_SET(fd->fd_Flags, FDF_PIPE) && FLAG_IS_CLEAR(fd->fd_Flags, FDF_NON_BLOCKING))) {
                        fam->fam_Error = __translate_io_error_to_errno(ioerr);
                    } else {
                        fam->fam_Error = EAGAIN;
                    }
                	goto out;
                }

                fd->fd_Position += (int64_t) result;

                /* Data for a thread of ours waiting on this pipe */
                if (FLAG_IS_SET(fd->fd_Flags, FDF_PIPE) && result > 0)
                    __pipe_ring(__clib4, (fd->fd_Original != NULL ? fd->fd_Original : fd)->fd_PipeId);
            } else
                fam->fam_Error = EBADF;

            break;

        case file_action_close:

        SHOWMSG("file_action_close");
            /* The following is almost guaranteed not to fail. */
            result = OK;

            if (!FLAG_IS_SET(fd->fd_Flags, FDF_IS_DIRECTORY) && !FLAG_IS_SET(fd->fd_Flags, FDF_PATH_ONLY)) {
                /* If this is an alias, just remove it. */

                is_aliased = __fd_is_aliased(fd);
                if (is_aliased) {
                    __remove_fd_alias(__clib4, fd);
                } else if (FLAG_IS_CLEAR(fd->fd_Flags, FDF_STDIO)) {
                    /* Should we reset this file into line buffered mode? */
                    if (FLAG_IS_SET(fd->fd_Flags, FDF_NON_BLOCKING) && FLAG_IS_SET(fd->fd_Flags, FDF_IS_INTERACTIVE)) {
                        /* Set canonical mode. */
                        if (fam->fam_DOSMode == DOSTRUE) {
                            if (fd->fd_File != BZERO)
                                SetMode(fd->fd_File, DOSFALSE);
                            fam->fam_DOSMode = DOSFALSE;
                        }
                    }

                    /* Are we allowed to close this file? */
                    if (FLAG_IS_CLEAR(fd->fd_Flags, FDF_NO_CLOSE) || FLAG_IS_SET(fd->fd_Flags, FDF_PIPE)) {
                        BOOL name_and_path_valid = FALSE;
                        struct ExamineData *fib = NULL;
                        BPTR parent_dir = BZERO;

                        /* Call a cleanup function, such as the one which releases locked records. */
                        if (fd->fd_Cleanup != NULL)
                            (*fd->fd_Cleanup)(__clib4, fd);

                        if (FLAG_IS_CLEAR(fd->fd_Flags, FDF_PIPE)) {
                            /* Not every file handle has a parent directory: console
                             * streams, NIL: and handler based devices in general do
                             * not. Failing to find one must never keep us from
                             * closing the file, or the programme would leave it
                             * locked behind when it exits. The parent directory is
                             * only needed for the unlink-on-close and SetProtection()
                             * bookkeeping further down, which is skipped if we could
                             * not get hold of it. */
                            parent_dir = ParentOfFH(fd->fd_File);
                            if (parent_dir == BZERO) {
                                SHOWMSG("couldn't find parent directory; closing the file anyway");
                            }
                        }

                        fib = ExamineObjectTags(EX_FileHandleInput, fd->fd_File, TAG_DONE);
                        if (fib != NULL && parent_dir != BZERO) {
                            name_and_path_valid = TRUE;
                        }

                        SHOWMSG("Closing file...");

						if (FLAG_IS_CLEAR(fd->fd_Flags, FDF_NO_CLOSE_BPTR)) {
#ifdef ARIAOS4
                            if (FLAG_IS_SET(fd->fd_Flags, FDF_IN_LEDGER)) {
                                __reap_untracked(__clib4);
                            }
#endif
                       		/* NIL: is handled by dos.library itself, without a handler (its
                       		 * fh_MsgPort is NULL). Close() frees such a handle but returns
                       		 * zero without setting IoErr(), so that result is not a failure.
                       		 * Look before Close(): it frees the handle in every case. */
                       		fh = BADDR(fd->fd_File);
                       		is_nil = (BOOL) (fh->fh_MsgPort == NULL);

                       		if (CANNOT Close(fd->fd_File) && NOT is_nil) {
                            	fam->fam_Error = __translate_io_error_to_errno(IoErr());
                            	SHOWMSG("CANNOT Close(fd->fd_File)");

                            	result = EOF;
                        	}
						}

                        if (fd->fd_File)
                            fd->fd_File = BZERO;

                        /* The write end of a pipe is gone: a waiting reader may
                         * now be at end-of-file. */
                        if (FLAG_IS_SET(fd->fd_Flags, FDF_PIPE) && FLAG_IS_SET(fd->fd_Flags, FDF_WRITE))
                            __pipe_ring(__clib4, fd->fd_PipeId);

                        if (__clib4->__unix_path_semantics) {
                            DECLARE_UTILITYBASE();

                            assert(UtilityBase != NULL);

                            /* Now that we have closed this file, know where it is and what its
                                 * name would be, check if we tried to unlink it earlier. If we did,
                                 * we'll try to finish the job here and now.
                                 */
                            if (name_and_path_valid) {
                                struct UnlinkNode *node;
                                struct UnlinkNode *uln_next;
                                struct UnlinkNode *uln;
                                BOOL file_deleted = FALSE;

                                assert(__clib4->__unlink_list.mlh_Head != NULL);

                                /* As unlink() changes the list */
                                ObtainSemaphore(&__clib4->__unlink_semaphore);

                                /* Check all files to be unlinked when this program exits. */
                                for (uln = (struct UnlinkNode *) __clib4->__unlink_list.mlh_Head;
                                     (uln_next = (struct UnlinkNode *) uln->uln_MinNode.mln_Succ) != NULL;
                                     uln = uln_next) {
                                    node = NULL;

                                    /* If the file name matches, check if the path matches, too. */
                                    if (Stricmp(FilePart(uln->uln_Name), fib->Name) == SAME) {
                                        BPTR old_dir;
                                        BPTR node_lock;
                                        BPTR path_lock = BZERO;

                                        /* Try to get a lock on the file first, then move on to
                                             * the directory it is stored in.
                                             */
                                        old_dir = SetCurrentDir(uln->uln_Lock);

                                        node_lock = Lock(uln->uln_Name, SHARED_LOCK);
                                        if (node_lock != BZERO) {
                                            path_lock = ParentDir(node_lock);

                                            UnLock(node_lock);
                                        }

                                        SetCurrentDir(old_dir);

                                        /* If we found the file's parent directory, check if it matches
                                             * the parent directory of the file we just closed.
                                             */
                                        if (path_lock != BZERO) {
                                            if (SameLock(path_lock, parent_dir) == LOCK_SAME)
                                                node = uln;

                                            UnLock(path_lock);
                                        }
                                    }

                                    /* If we found that this file was set up for deletion,
                                         * delete it here and now.
                                         */
                                    if (node != NULL) {
                                        if (NOT file_deleted) {
                                            BPTR old_dir;
                                            old_dir = SetCurrentDir(parent_dir);

                                            if (Delete(fib->Name)) {
                                                file_deleted = TRUE;
                                                name_and_path_valid = FALSE;
                                            }

                                            SetCurrentDir(old_dir);
                                        }

                                        if (file_deleted) {
                                            Remove((struct Node *) node);
                                            /* The directory unlink() locked to find the file again */
                                            if (node->uln_Lock != BZERO)
                                                UnLock(node->uln_Lock);
                                            __free_r(__clib4, node);
                                        }
                                    }
                                }

                                ReleaseSemaphore(&__clib4->__unlink_semaphore);
                            }
                        }

                        /* If we have closed the file, clear FDF_IN_USE flag */
                        if (result == OK && FLAG_IS_CLEAR(fd->fd_Flags, FDF_STDIO))
                            CLEAR_FLAG(fd->fd_Flags, FDF_IN_USE);

#ifdef USE_TEMPFILES
                        /* If it is a PIPE file used with USE_TEMPFILES defined we need to remove it on close */
                        if (FLAG_IS_SET(fd->fd_Flags, FDF_PIPE)) {
                            char pipe_name[1024] = {0};
                            snprintf(pipe_name, sizeof(pipe_name), "T:%s", fib->Name);
                            Delete(pipe_name);
                        }
#endif

                        if (FLAG_IS_SET(fd->fd_Flags, FDF_CREATED) && name_and_path_valid &&
                            FLAG_IS_CLEAR(fd->fd_Flags, FDF_PIPE)) {
                            BPTR old_dir;
                            old_dir = SetCurrentDir(parent_dir);
                            SetProtection(fib->Name, 0);
                            SetCurrentDir(old_dir);
                        }

                        FreeDosObject(DOS_EXAMINEDATA, fib);
                        if (parent_dir != BZERO)
                            UnLock(parent_dir);
                    }
                } else {
                    // FDF_STDIO is set — this close is for a STDIO fd (stdin/stdout/stderr).
                    // Clear FDF_STDIN_AS_SOCKET just in case it was used as socket.
                    is_stdio = TRUE;
                    if (FLAG_IS_SET(fd->fd_Flags, FDF_STDIN_AS_SOCKET)) {
                        CLEAR_FLAG(fd->fd_Flags, FDF_STDIN_AS_SOCKET);
                    }
                }
            } else {
                is_aliased = FALSE;

                if (fd->fd_DefaultFile != BZERO) {
#ifdef ARIAOS4
                    if (FLAG_IS_SET(fd->fd_Flags, FDF_IN_LEDGER))
                        __reap_untracked(__clib4);
#endif
                    UnLock(fd->fd_DefaultFile);
                    fd->fd_DefaultFile = BZERO;
                }
            }

            if (fd_locked) {
                __fd_unlock(fd);
                fd_locked = FALSE;
            }

            /* Free the lock semaphore now. */
            if (NOT is_aliased && !is_stdio) {
                /* Free fd_Aux if it was allocated (e.g., for termios or path names) */
                if (fd->fd_Aux != NULL) {
                    /* Only free if it's termios - for path names, fd_Aux points to static/stack memory */
                    if (FLAG_IS_SET(fd->fd_Flags, FDF_TERMIOS)) {
                        free(fd->fd_Aux);
                    }
                    fd->fd_Aux = NULL;
                }

                __delete_mutex(fd->fd_Lock);
            }

            /* Clear the fd struct only for non-STDIO file descriptors.
             * STDIO fds (stdin/stdout/stderr) must survive close() because
             * the IOB layer still references them. Zeroing a STDIO fd would
             * destroy fd_Flags (including FDF_IN_USE), causing the next
             * open() to reuse slot 0/1/2 and corrupt stdin/stdout/stderr. */
            if (!is_stdio) {
                memset(fd, 0, sizeof(*fd));
                fd = NULL;
            }

            break;

        case file_action_seek:
            SHOWMSG("file_action_seek");

            /* A pipe has no file position: POSIX lseek() fails with ESPIPE. */
            if (FLAG_IS_SET(fd->fd_Flags, FDF_PIPE)) {
                fam->fam_Error = ESPIPE;
                goto out;
            }

            if (!FLAG_IS_SET(fd->fd_Flags, FDF_IS_DIRECTORY) && !FLAG_IS_SET(fd->fd_Flags, FDF_PATH_ONLY)) {
                /* Reset error to OK */
                fam->fam_Error = OK;

                if (fam->fam_Mode == SEEK_CUR)
                    new_mode = OFFSET_CURRENT;
                else if (fam->fam_Mode == SEEK_SET)
                    new_mode = OFFSET_BEGINNING;
                else
                    new_mode = OFFSET_END;

                if (FLAG_IS_SET(fd->fd_Flags, FDF_CACHE_POSITION)) {
                    current_position = fd->fd_Position;
                } else {
                    int64_t position;

                    /* A handler that cannot seek, such as a console, makes
                       GetFilePosition() return 0 and sets IoErr(); NIL: returns 0
                       and does not touch IoErr() at all. Clear it first, so that
                       an error code left by an earlier call is not taken for a
                       failure. */
                    SetIoErr(0);
                    position = GetFilePosition(file);
                    if (position == GETPOSITION_ERROR || IoErr() != OK) {
                        fam->fam_Error = EBADF;
                        goto out;
                    }

                    current_position = position;
                }
                new_position = current_position;

                switch (new_mode) {
                    case OFFSET_CURRENT:
                        new_position += fam->fam_Offset;
                        break;

                    case OFFSET_BEGINNING:
                        new_position = fam->fam_Offset;
                        break;

                    case OFFSET_END:
                        file_size = GetFileSize(file);
                        if (file_size != GETPOSITION_ERROR) {
                            new_position = file_size + fam->fam_Offset;
                            fib_is_valid = TRUE;
                        }

                        break;
                }
                /* if new_position is < 0. Force it to 0 */
                if (new_position < 0) {
                    ChangeFilePosition(file, 0, OFFSET_BEGINNING);
                    fd->fd_Position = new_position = 0;
                } else if (new_position != current_position) {
                    int64_t position = ChangeFilePosition(file, fam->fam_Offset, new_mode);

                    /* Same as above: verify that what we got out of
                           Seek() is really an error and not a valid
                           file position. */
                    if (position == CHANGE_FILE_ERROR) {
                        fam->fam_Error = __translate_io_error_to_errno(IoErr());

                        if (__clib4->__unix_path_semantics) {
                            /* Check if this operation failed because the file is shorter than
                                   the new file position. First, we need to find out if the file
                                   is really shorter than required. If not, then it must have
                                   been a different error. */
                            exd = ExamineObjectTags(EX_FileHandleInput, file, TAG_DONE);
                            if ((NOT fib_is_valid && exd == NULL) || (exd == NULL) ||
                                (new_position <= (int64_t) exd->FileSize))
                                goto out;

                            /* Don't extend if the file is opened read-only */
                            if (FLAG_IS_CLEAR(fd->fd_Flags, FDF_WRITE)) {
                                fam->fam_Error = EPERM;
                                goto out;
                            }

                            /* Now try to make that file larger. */
                            if (__grow_file_size(__clib4, fd, new_position - (int64_t) exd->FileSize) < 0) {
                                fam->fam_Error = __translate_io_error_to_errno(IoErr());
                                FreeDosObject(DOS_EXAMINEDATA, exd);
                                goto out;
                            }
                            fam->fam_Error = OK;
                            FreeDosObject(DOS_EXAMINEDATA, exd);
                        } else {
                            goto out;
                        }
                    } else {
                        new_position = GetFilePosition(file);
                        if (new_position == GETPOSITION_ERROR) {
                            fam->fam_Error = __translate_io_error_to_errno(IoErr());
                            goto out;
                        }
                    }

                    fd->fd_Position = new_position;
                }

                result = new_position;
            } else
                fam->fam_Error = EBADF;

            break;

        case file_action_set_blocking:

            SHOWMSG("file_action_set_blocking");

            if (!FLAG_IS_SET(fd->fd_Flags, FDF_IS_DIRECTORY) && !FLAG_IS_SET(fd->fd_Flags, FDF_PATH_ONLY)) {
                if (FLAG_IS_SET(fd->fd_Flags, FDF_IS_INTERACTIVE) || FLAG_IS_SET(fd->fd_Flags, FDF_PIPE)) {
                    LONG mode;

                    SHOWMSG("changing the mode");

                    if (FLAG_IS_SET(fd->fd_Flags, FDF_PIPE)) {
                        D(("Set Pipe blocking mode to %s", fam->fam_Arg ? "blocking" : "non-blocking"));
                        if (fam->fam_Arg != 0)
                            mode = SBM_BLOCKING;
                        else
                            mode = SBM_NON_BLOCKING;

                        int32 r = SetBlockingMode(file, mode);

                        if (r == 0 || r == -1) {
                            fam->fam_Error = __translate_io_error_to_errno(IoErr());
                            goto out;
                        }
                    } else {
                        D(("Set Dos file blocking mode to %s", fam->fam_Arg ? "canonical" : "raw"));
                        if (fam->fam_Arg != 0)
                            mode = DOSFALSE; /* buffered mode */
                        else
                            mode = DOSTRUE; /* single character mode */

                        if (CANNOT SetMode(file, mode)) {
                            fam->fam_Error = __translate_io_error_to_errno(IoErr());
                            goto out;
                        }
                    }

                    result = OK;
                } else {
                    SHOWMSG("can't do anything here");

                    fam->fam_Error = EBADF;
                }
            } else
                fam->fam_Error = EBADF;

            break;

        case file_action_examine:

            SHOWMSG("file_action_examine");

            /* A directory (or O_PATH) descriptor holds a lock, not a file
               handle: its file system is the lock's port, as stat() reports
               it. Read as a FileHandle, the lock gave a wrong st_dev. */
            if (FLAG_IS_SET(fd->fd_Flags, FDF_IS_DIRECTORY) || FLAG_IS_SET(fd->fd_Flags, FDF_PATH_ONLY)) {
                struct Lock *fl = BADDR(file);

                fam->fam_FileInfo = ExamineObjectTags(EX_LockInput, file, TAG_DONE);
                if (fam->fam_FileInfo == NULL) {
                    SHOWMSG("couldn't examine the directory");

                    fam->fam_Error = __translate_io_error_to_errno(IoErr());
                    goto out;
                }

                fam->fam_FileSystem = fl->fl_Port;
                result = OK;
                break;
            }

            fh = BADDR(file);

            /* Special treatment for "NIL:", for which we make some stuff up. */
            if (fh->fh_MsgPort == NULL) {
                
                /* Make up some stuff for this stream. */
                memset(fam->fam_FileInfo, 0, sizeof(*fam->fam_FileInfo));

                DateStamp(&fam->fam_FileInfo->Date);

                // TODO - Check this on OS4 with NIL:
                fam->fam_FileInfo->Type = ST_NIL;
            } else {
                fam->fam_FileInfo = ExamineObjectTags(EX_FileHandleInput, file, TAG_DONE);
                if (fam->fam_FileInfo == NULL) {
                    LONG error;

                    /* So that didn't work. Did the file system simply fail to
                        respond to the request or is something more sinister
                        at work? */
                    error = IoErr();
                    if (error != ERROR_ACTION_NOT_KNOWN) {
                        SHOWMSG("couldn't examine the file");

                        fam->fam_Error = __translate_io_error_to_errno(error);
                        goto out;
                    }

                    /* OK, let's have another look at this file. Could it be a console stream? */
                    if (NOT IsInteractive(file)) {
                        SHOWMSG("whatever it is, we don't know");

                        fam->fam_Error = ENOSYS;
                        goto out;
                    }

                    /* Create an empty examineData struct */
                    struct ExamineData *examineData = __malloc_r(__clib4, sizeof(struct ExamineData));
                    fam->fam_FileInfo = examineData;

                    /* Make up some stuff for this stream. */
                    memset(fam->fam_FileInfo, 0, sizeof(*fam->fam_FileInfo));

                    DateStamp(&fam->fam_FileInfo->Date);

                    // TODO - Check this on OS4 with CON:
                    fam->fam_FileInfo->Type = ST_CONSOLE;
                }
            }
            fam->fam_FileSystem = fh->fh_MsgPort;
            result = OK;
            break;

        default:
            SHOWVALUE(fam->fam_Action);

            fam->fam_Error = EBADF;
            break;
    }

out:
    if (append_lock_res != NULL)
        ReleaseSemaphore(&append_lock_res->appendLock);

    if (fd != NULL && fd_locked)
        __fd_unlock(fd);

    if (fam->fam_Action == file_action_close)
        __stdio_unlock(__clib4);

    SHOWVALUE(result);

    RETURN(result);
    return (result);
}

/* A blocking pipe read or write that a signal, ^C, kill() or exit() cut
 * short returns from fd_hook_once() with *interrupted set, after the
 * descriptor's lock is released. Only now is the signal acted on: its
 * action may close this descriptor (the exit path) and its handler may use
 * it. Then, as POSIX has it, the call fails with EINTR if a handler
 * installed without SA_RESTART ran, and starts again if only others ran (or
 * none: an ignored ^C). A write that had written part of its data returns
 * that count if such a handler ran, and otherwise goes on with the rest:
 * a write is only short when it was interrupted. */
int64_t
__fd_hook_entry(struct _clib4 *__clib4, struct fd *fd, struct file_action_message *fam) {
    char *data = fam->fam_Data;
    int size = fam->fam_Size;
    int64_t written = 0;
    int64_t result;

    for (;;) {
        uint32_t interrupting = __clib4->__signals_interrupting;
        BOOL interrupted = FALSE;

        result = fd_hook_once(__clib4, fd, fam, interrupting, &interrupted);

        if (!interrupted)
            break;

        __check_abort_f(__clib4);

        if (__clib4->__signals_interrupting != interrupting) {
            if (result == EOF && written == 0)
                fam->fam_Error = EINTR;
            break;
        }

        /* Only an ignored or SA_RESTART signal: start again, with the data
           a write has not written yet. */
        if (result != EOF) {
            if (fam->fam_Action != file_action_write || result >= fam->fam_Size)
                break;
            written += result;
            fam->fam_Data += result;
            fam->fam_Size -= (int) result;
        }
    }

    fam->fam_Data = data;
    fam->fam_Size = size;

    if (written > 0)
        return (result == EOF) ? written : written + result;

    return result;
}
