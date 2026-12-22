/*
 * $Id: socket_ioctl.c,v 1.17 2024-07-04 10:41:15 clib4devs Exp $
*/

#ifndef _FCNTL_HEADERS_H
#include "fcntl_headers.h"
#endif /* _FCNTL_HEADERS_H */

#ifndef _SOCKET_HEADERS_H
#include "socket_headers.h"
#endif /* _SOCKET_HEADERS_H */

#ifndef _STDARG_H
#include <stdarg.h>
#endif /* _STDARG_H */

#include <proto/intuition.h>

#include <limits.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <devices/conunit.h>



int
getCurrentCliActionMode(void) {
    int consoleMode = ID_CON;  // Return normal mode on error
    struct Task *task = FindTask(NULL);
    if (task->tc_Node.ln_Type == NT_PROCESS) {
        struct MsgPort *port = ((struct Process *) task)->pr_ConsolePort;
        if (port != NULL) {
            struct ConsoleWindowData *conData = ObtainConsoleDataTags(OCD_MsgPortInput, port, TAG_END);
            if (conData != NULL) {
                consoleMode = conData->ConsoleType;
                ReleaseConsoleData(conData);
            }
        }
    }

    return consoleMode;
}

struct Window *
getCurrentCliWindow(void) {
    struct Window *cliWindow = NULL;
    struct Task *task = FindTask(NULL);
    if (task->tc_Node.ln_Type == NT_PROCESS) {
        struct MsgPort *port = ((struct Process *) task)->pr_ConsolePort;
        if (port != NULL) {
            struct ConsoleWindowData *conData = ObtainConsoleDataTags(OCD_MsgPortInput, port, TAG_END);
            if (conData != NULL) {
                cliWindow = conData->ConsoleWindow;
                ReleaseConsoleData(conData);
            }
        }
    }

    return cliWindow;
}

/* The console window behind a descriptor, or BZERO when the descriptor is
 * no terminal: a socket, a pipe, a directory, or a file or device that is
 * not interactive (the test isatty() makes). */
static BPTR
tty_handle(struct fd *fd) {
    BPTR file;

    if (FLAG_IS_SET(fd->fd_Flags, FDF_IS_SOCKET) || FLAG_IS_SET(fd->fd_Flags, FDF_PIPE) ||
        FLAG_IS_SET(fd->fd_Flags, FDF_IS_DIRECTORY))
        return BZERO;

    file = __resolve_fd_file(fd);
    if (file == BZERO)
        return BZERO;

    if (FLAG_IS_CLEAR(fd->fd_Flags, FDF_IS_INTERACTIVE) && FLAG_IS_CLEAR(fd->fd_Flags, FDF_IS_SERIAL) &&
        NOT IsInteractive(file))
        return BZERO;

    return file;
}

/* The mode to put the console back in after a size request: raw when the
 * descriptor was switched to non-canonical input with tcsetattr(). */
static LONG
tty_mode(struct fd *fd) {
    if (FLAG_IS_SET(fd->fd_Flags, FDF_TERMIOS) && fd->fd_Aux != NULL &&
        FLAG_IS_CLEAR(((struct termios *) fd->fd_Aux)->c_lflag, ICANON))
        return DOSTRUE;

    return DOSFALSE;
}

/* The size of the console window behind a handle, read from the console
 * unit (columns cu_XMax + 1, rows cu_YMax + 1) and the window. It used to be
 * asked with a window status request: that put the console in raw mode,
 * and the answer had to be read from the input, where keys typed ahead of
 * it were taken for the answer (and lost) and the answer could be left for
 * the program to read as input. This touches neither the mode nor the
 * input. FALSE for a handle that is not a console window (a serial line,
 * another handler, a console whose window is closed). */
static BOOL readSize(BPTR fh, uint32 *rows, uint32 *columns, uint32 *xpixel, uint32 *ypixel) {
    struct ConsoleWindowData *cd;
    BOOL ok = FALSE;

    cd = ObtainConsoleDataTags(OCD_FileHandleInput, fh, TAG_END);
    if (cd == NULL)
        return FALSE;

    if (cd->ConsoleIO != NULL && cd->ConsoleIO->io_Unit != NULL) {
        struct ConUnit *cu = (struct ConUnit *) cd->ConsoleIO->io_Unit;
        struct Window *w = cd->ConsoleWindow;

        *columns = (uint32) cu->cu_XMax + 1;
        *rows = (uint32) cu->cu_YMax + 1;
        *xpixel = (w != NULL) ? (uint32) (w->Width - w->BorderLeft - w->BorderRight) : 0;
        *ypixel = (w != NULL) ? (uint32) (w->Height - w->BorderTop - w->BorderBottom) : 0;
        ok = TRUE;
    }

    ReleaseConsoleData(cd);

    return ok;
}

/* Append the sequence for one dimension: CSI n t sets the page length
 * (rows), CSI n u the line length (columns), each as a count; without a
 * count ('bare'), the console takes its size from its window again and
 * follows the window when that is resized. 0 leaves the dimension alone. */
static void
appendSize(char *buffer, size_t size, uint32 wanted, BOOL bare, char final) {
    size_t used = strlen(buffer);

    if (wanted == 0)
        return;

    if (bare)
        snprintf(buffer + used, size - used, "\x9b%c", final);
    else
        snprintf(buffer + used, size - used, "\x9b%lu%c", (unsigned long) wanted, final);
}

static BOOL writeSize(BPTR fh, LONG mode, uint32 rows, uint32 columns, uint32 window_rows, uint32 window_columns) {
    BOOL success = FALSE;

    if (fh) {
        char buffer[51] = {0};
        /* A size set with a count does not show in the console unit
           (readSize() still gives the window's). So the window's own size
           is sent without a count: that is how a program that narrowed the
           console puts it back. A bare sequence makes the console take
           both dimensions from its window, so it is sent only when every
           dimension asked for is the window's; otherwise each is a count. */
        BOOL bare = (rows == 0 || rows == window_rows) && (columns == 0 || columns == window_columns);

        appendSize(buffer, sizeof(buffer), rows, bare, 't');
        appendSize(buffer, sizeof(buffer), columns, bare, 'u');
        if (buffer[0] == '\0')
            return TRUE;

        /* SetMode returns success/failure, not the previous mode.
         * Afterwards the console goes back to the mode the descriptor's
         * termios settings ask for. */
        SetMode(fh, DOSTRUE); /* RAW mode for escape-sequence write */
        int bufferLen = strlen(buffer);
        int bytesWritten = Write(fh, buffer, bufferLen);
        if (bytesWritten == bufferLen) {
            /* The console window of this handle, not the program's own
               Shell window, which may be another one */
            struct ConsoleWindowData *cd = ObtainConsoleDataTags(OCD_FileHandleInput, fh, TAG_END);
            struct Window *cliWindow = (cd != NULL) ? cd->ConsoleWindow : NULL;
            if (cliWindow != NULL) {
                struct IntuitionIFace *IIntuition = NULL;
                struct Library *IntuitionBase;

                IntuitionBase = OpenLibrary("intuition.library", 53);
                if (IntuitionBase != NULL) {
                    IIntuition = (struct IntuitionIFace *) GetInterface(IntuitionBase, "main", 1, 0);
                    if (IIntuition == NULL) {
                        CloseLibrary(IntuitionBase);
                        IntuitionBase = NULL;
                    } else {
                        /* This is an hack to refresh the current window.
                         * Notice that not the main AmigaShell window will be resized but only the active tab
                         * This means that all other active tabs will use the same rows and cols
                         * Check tty-size.c example
                         */
                        SetWindowAttrs(cliWindow, WA_Width, cliWindow->Width + 1, WA_Height, cliWindow->Height + 1, TAG_DONE);
                        SetWindowAttrs(cliWindow, WA_Width, cliWindow->Width - 1, WA_Height, cliWindow->Height - 1, TAG_DONE);
                    }
                }
                if (IIntuition != NULL) {
                    DropInterface((struct Interface *) IIntuition);
                    IIntuition = NULL;
                }
                if (IntuitionBase != NULL) {
                    CloseLibrary(IntuitionBase);
                    IntuitionBase = NULL;
                }
            }
            if (cd != NULL)
                ReleaseConsoleData(cd);
            success = TRUE;
        }
        SetMode(fh, mode);
    }

    return success;
}

/*
 * Bytes that can be read from a non-socket descriptor without blocking.
 *
 * Linux answers this for pipes, files and ttys alike, and portable code leans
 * on it -- InputStream.available(), "is there input waiting", drain loops.
 * There is no single DOS call for it, so:
 *
 *   pipes    PIPE: reports the queued byte count as the handle's size.  There
 *            is no position to subtract; a pipe is not seekable.
 *   files    size minus the current position, the classic definition.
 *   other    0.  Consoles have no count to give (WaitForChar answers whether,
 *            not how many), and 0 is the safe answer: available() promises
 *            only that this many bytes will not block, never that no more
 *            exist.
 *
 * Never fails: it reports 0 rather than an error, because "I cannot tell" and
 * "nothing waiting" lead a caller to the same next step -- try a read.
 */
static int
__fionread_bytes(struct fd *fd) {
    struct ExamineData *fib;
    int64_t size, position;
    int bytes = 0;

    if (fd == NULL || fd->fd_File == BZERO)
        return 0;

    fib = ExamineObjectTags(EX_FileHandleInput, fd->fd_File, TAG_DONE);
    if (fib == NULL)
        return 0;

    size = (int64_t) fib->FileSize;
    FreeDosObject(DOS_EXAMINEDATA, fib);

    if (size <= 0)
        return 0;

    if (FLAG_IS_SET(fd->fd_Flags, FDF_PIPE)) {
        /* A pipe is not seekable and has no position to subtract: what PIPE:
           reports as the size IS the amount queued. */
        position = 0;
    } else {
        position = (int64_t) GetFilePosition(fd->fd_File);
        if (position < 0)
            position = 0;               /* not seekable; treat as "at the start" */
    }

    if (size > position) {
        int64_t avail = size - position;

        bytes = (int) (avail > (int64_t) INT_MAX ? (int64_t) INT_MAX : avail);
    }

    return bytes;
}

int
ioctl(int sockfd, int request, ... /* char *arg */) {
    va_list arg;
    char *param;
    struct fd *fd = NULL;
    int result = ERROR;
    struct _clib4 *__clib4 = __CLIB4;

    ENTER();

    SHOWVALUE(sockfd);
    SHOWVALUE(request);

    __set_errno(0);
    DECLARE_SOCKETBASE_NOLAZY_R(__clib4);

    /* Close-on-exec is a property of the descriptor, whatever it refers
       to: the same flag fcntl(F_SETFD, FD_CLOEXEC) sets and clears. */
    if (request == (int) FIOCLEX || request == (int) FIONCLEX) {
        fd = __get_file_descriptor(__clib4, sockfd);
        if (fd == NULL) {
            __set_errno(EBADF);
            goto out;
        }

        __fd_lock(fd);

        /* The flag lives in the table entry of the descriptor given, not
           in the entry of the original it may be a duplicate of. */
        if (request == (int) FIOCLEX)
            SET_FLAG(__clib4->__fd[sockfd]->fd_Flags, FDF_CLOEXEC);
        else
            CLEAR_FLAG(__clib4->__fd[sockfd]->fd_Flags, FDF_CLOEXEC);

        __fd_unlock(fd);

        result = OK;
        goto out;
    }

    if (request != TIOCGWINSZ && request != TIOCSWINSZ) {
        if (FLAG_IS_SET(__clib4->__fd[sockfd]->fd_Flags, FDF_IS_SOCKET)) {
            assert(sockfd >= 0 && sockfd < __clib4->__num_fd);
            assert(__clib4->__fd[sockfd] != NULL);
            assert(FLAG_IS_SET(__clib4->__fd[sockfd]->fd_Flags, FDF_IN_USE));

            fd = __get_file_descriptor_socket(__clib4, sockfd);
            if (fd == NULL)
                goto out;

            __fd_lock(fd);

            va_start(arg, request);
            param = va_arg(arg, char *);
            va_end(arg);

            SHOWPOINTER(param);

            result = __IoctlSocket(fd->fd_Socket, request, param);
            if (result == 0) {
                const int *option = (const int *) param;

                if (request == (int) FIONBIO) {
                    if ((*option) != 0)
                        SET_FLAG(fd->fd_Flags, FDF_NON_BLOCKING);
                    else
                        CLEAR_FLAG(fd->fd_Flags, FDF_NON_BLOCKING);
                } else if (request == (int) FIOASYNC) {
                    if ((*option) != 0)
                        SET_FLAG(fd->fd_Flags, FDF_ASYNC_IO);
                    else
                        CLEAR_FLAG(fd->fd_Flags, FDF_ASYNC_IO);
                }
            }

            __fd_unlock(fd);
        } else {
            /* Not a socket: a plain file, a pipe, a console.
             *
             * The test used to read "request != FIONBIO", which is inverted, so
             * FIONBIO -- the one request this branch could actually serve --
             * fell through and did nothing, while EVERY OTHER request was
             * treated as if its argument were the FIONBIO flag.  ioctl(fd,
             * FIONREAD, &n) therefore set or cleared O_NONBLOCK according to
             * whatever happened to be in the caller's uninitialised n, left n
             * untouched, and returned success.  Callers read that as a byte
             * count: OpenJDK's available() does exactly this, and got stack
             * garbage, which is a wrong answer no caller can defend against. */
            fd = __get_file_descriptor(__clib4, sockfd);
            if (fd == NULL)
                goto out;

            __fd_lock(fd);

            va_start(arg, request);
            param = va_arg(arg, char *);
            va_end(arg);

            SHOWPOINTER(param);

            if (request == (int) FIONBIO) {
                const int *option = (const int *) param;
                BOOL non_blocking = ((*option) != 0);
                BOOL is_non_blocking = FLAG_IS_SET(fd->fd_Flags, FDF_NON_BLOCKING) ? TRUE : FALSE;

                /* A pipe reads and writes without waiting only when its PIPE:
                 * handle is in non-blocking mode, so switch the handle as
                 * fcntl(F_SETFL, O_NONBLOCK) does, not just the flag. */
                if (FLAG_IS_SET(fd->fd_Flags, FDF_PIPE) && non_blocking != is_non_blocking) {
                    struct file_action_message fam;

                    fam.fam_Action = file_action_set_blocking;
                    fam.fam_Arg = !non_blocking;
                    fam.fam_Error = 0;

                    if ((*fd->fd_Action)(__clib4, fd, &fam) < 0) {
                        __set_errno(fam.fam_Error);
                        __fd_unlock(fd);
                        goto out;
                    }
                }

                if (non_blocking)
                    SET_FLAG(fd->fd_Flags, FDF_NON_BLOCKING);
                else
                    CLEAR_FLAG(fd->fd_Flags, FDF_NON_BLOCKING);

                result = OK;
            } else if (request == (int) FIONREAD) {
                int *bytes = (int *) param;

                if (bytes == NULL) {
                    __set_errno(EFAULT);
                } else {
                    *bytes = __fionread_bytes(fd);
                    result = OK;
                }
            } else {
                /* Say so rather than claim success: a caller that cannot tell
                 * "unsupported" from "done" has no way to fall back. ENOTTY
                 * is the error POSIX gives for a request the descriptor does
                 * not support, and the one callers test for. */
                __set_errno(ENOTTY);
            }

            __fd_unlock(fd);
        }
    } else {
        /* TIOCGWINSZ and TIOCSWINSZ: the size of the console window the
           descriptor is, asked of that console (not of Output(), which may
           be another console, a file or nothing). A descriptor that is not
           a terminal has no window size: ENOTTY, as on Linux and BSD, so a
           caller falls back to its defaults or $COLUMNS/$LINES. */
        struct winsize *size;
        BPTR tty;

        va_start(arg, request);
        size = va_arg(arg, struct winsize *);
        va_end(arg);

        fd = __get_file_descriptor(__clib4, sockfd);
        if (fd == NULL) {
            __set_errno(EBADF);
            goto out;
        }

        __fd_lock(fd);

        tty = tty_handle(fd);
        if (tty == BZERO) {
            __set_errno(ENOTTY);
        } else if (size == NULL) {
            __set_errno(EFAULT);
        } else if (request == TIOCGWINSZ) {
            uint32 cols, rows, xpixel, ypixel;

            /* An interactive handle that is no console window has no size
               to give: ENOTTY, so the caller falls back to its defaults or
               $COLUMNS/$LINES. */
            if (readSize(tty, &rows, &cols, &xpixel, &ypixel)) {
                size->ws_row = (unsigned short) rows;
                size->ws_col = (unsigned short) cols;
                size->ws_xpixel = (unsigned short) xpixel;
                size->ws_ypixel = (unsigned short) ypixel;
                result = OK;
            } else {
                __set_errno(ENOTTY);
            }
        } else {
            uint32 cols, rows, xpixel, ypixel;

            /* Only a console window has a size to set: ENOTTY otherwise,
               as for TIOCGWINSZ. A 0 keeps that dimension as it is; the
               window's own size hands the size back to the window (see
               writeSize()). */
            if (!readSize(tty, &rows, &cols, &xpixel, &ypixel)) {
                __set_errno(ENOTTY);
            } else {
                if (writeSize(tty, tty_mode(fd), size->ws_row, size->ws_col, rows, cols))
                    result = OK;
                else
                    __set_errno(EIO);
            }
        }

        __fd_unlock(fd);
    }

out:

    __check_abort_f(__clib4);

    RETURN(result);
    return (result);
}
