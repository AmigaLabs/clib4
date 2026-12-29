/*
 * $Id: stdio_popen.c,v 1.10 2008-05-07 09:33:55 clib4devs Exp $
*/

#ifndef _STDIO_HEADERS_H
#include "stdio_headers.h"
#endif /* _STDIO_HEADERS_H */

#ifndef _STDLIB_MEMORY_H
#include "stdlib_memory.h"
#endif /* _STDLIB_MEMORY_H */

#include "children.h"
#include "spawn_utils.h"
#include <fcntl.h>
#include <sys/wait.h>

int
pclose(FILE *stream) {
    int result = ERROR;

    ENTER();

    SHOWPOINTER(stream);

    assert(stream != NULL);

    __check_abort();

    if (stream == NULL) {
        SHOWMSG("invalid stream parameter");

        __set_errno(EFAULT);
        goto out;
    }

    int status = 0;
    pid_t pid = findSpawnedChildrenPidByPipe(stream);
    SHOWVALUE(pid);

    /* Close the stream before waiting for the command: a command reading
       its input sees end-of-file only once our end is closed, and one
       writing to a pipe nobody reads any more is stopped by the broken
       pipe. Until then neither can end. */
    SHOWMSG("Closing stream.");
    fclose(stream);

    /* Not a stream of popen(), or its child has been waited for already.
       waitpid(-1) would take the status of any other child. */
    if (pid == -1) {
        __set_errno(ECHILD);
        goto out;
    }

    if (waitpid(pid, &status, 0) == pid)
        result = status;

out:

    RETURN(result);
    return (result);
}

FILE *
popen(const char *command, const char *type) {
    struct name_translation_info command_nti;
    char *command_copy = NULL;
    BPTR input = BZERO;
    BPTR output = BZERO;
    BPTR error = BZERO;
    char pipe_file_name[64];
    FILE *result = NULL;
    LONG status;
    int i;
	uint32 ret;
    char *fd_inherit = NULL;
    int pipe_fd;
    struct spawnData data;

    struct _clib4 *__clib4 = __CLIB4;

    ENTER();

    SHOWSTRING(command);
    SHOWSTRING(type);

    assert(command != NULL && type != NULL);

    __check_abort_f(__clib4);

    if (command == NULL || type == NULL) {
        SHOWMSG("invalid parameters");

        __set_errno_r(__clib4, EFAULT);
        goto out;
    }

    /* The first character selects the access mode: read or write. We don't
       support anything else. */
    switch (type[0]) {
        case 'r':
            SHOWMSG("read mode");
            break;
        case 'w':
            SHOWMSG("write mode");
            break;
        default:
            D(("unsupported access mode '%lc'", type[0]));
            __set_errno(EINVAL);
            goto out;
    }

    /* The current PIPE: device only supports unidirectional connections. Worse: even if
       a PIPE: device with bidirectional connection support were available, we would
       be unable to detect this property. */
    if ((type[1] == '+') || (type[1] != '\0' && type[2] == '+')) {
        D(("unsupported access mode '%s'", type));

        __set_errno(EINVAL);
        goto out;
    }

    if (__clib4->__unix_path_semantics) {
        char just_the_command_name[MAXPATHLEN + 1];
        BOOL quotes_needed = FALSE;
        char *command_name;
        size_t command_len;
        BOOL have_quote;
        size_t len;

        /* We may need to replace the path specified for the command,
            so let's figure out first how long the command name,
            including everything, really is. */
        len = strlen(command);
        command_len = len;

        have_quote = FALSE;
        for (i = 0; i < (int) len; i++) {
            if (command[i] == '\"') {
                quotes_needed = TRUE;

                have_quote ^= TRUE;
            }

            if ((command[i] == ' ' || command[i] == '\t') && NOT have_quote) {
                command_len = i;
                break;
            }
        }

        /* This may be too long for proper translation... */
        if (command_len > MAXPATHLEN) {
            __set_errno_r(__clib4, ENAMETOOLONG);

            result = NULL;
            goto out;
        }

        /* Grab the command name itself, then have it translated. */
        command_name = just_the_command_name;
        for (i = 0; (size_t) i < command_len; i++) {
            if (command[i] != '\"')
                (*command_name++) = command[i];
        }

        (*command_name) = '\0';

        command_name = just_the_command_name;

        if (__translate_unix_to_amiga_command_name((const char **) &command_name, &command_nti) != 0) {
            result = NULL;
            goto out;
        }

        /* Now put it all together again */
        command_copy = __malloc_r(__clib4, 1 + strlen(command_name) + 1 + strlen(&command[command_len]) + 1);
        if (command_copy == NULL) {
            __set_errno_r(__clib4, ENOMEM);

            result = NULL;
            goto out;
        }

        if (quotes_needed) {
            command_copy[0] = '\"';
            strcpy(&command_copy[1], command_name);
            strcat(command_copy, "\"");
        } else {
            strcpy(command_copy, command_name);
        }

        strcat(command_copy, &command[command_len]);

        command = command_copy;
    }

    /* Build a unique name for the pipe stream to open: the calling task
       (unique among running tasks, also for threads of one program), a
       per-process counter (unique among this task's calls) and the time
       (against a task address reused by a later program). The pipe is a
       plain blocking one: the command writes to it or reads from it as its
       standard output or input. */
    snprintf(pipe_file_name, sizeof(pipe_file_name), "PIPE:popen.%lx.%lx.%lx",
             (unsigned long) FindTask(NULL), (unsigned long) __clib4->__pipenum++, (unsigned long) time(NULL));

    SHOWSTRING(pipe_file_name);

    /* Now open the input and output streams for the program to launch. */
    if (type[0] == 'r') {
        /* Read mode: we want to read the output of the program; the program
           should read from "NIL:". */
        input = Open("NIL:", MODE_OLDFILE);
        if (input != BZERO) {
            output = Open(pipe_file_name, MODE_NEWFILE);
        }
    } else {
        /* Write mode: we want to send data to the program; the program
           should write to "NIL:". Its input is the reading end of the
           pipe: a PIPE: handle opened with MODE_NEWFILE is a writer, and
           a Read() from it returns end-of-file at once. */
        input = Open(pipe_file_name, MODE_OLDFILE);
        if (input != BZERO)
            output = Open("NIL:", MODE_OLDFILE);
    }
    // error = DupFileHandle(ErrorOutput()); //
    error = Open("NIL:", MODE_OLDFILE);

    /* Check if both I/O streams could be opened. */
    if (input == BZERO || output == BZERO || error == BZERO) {
        SHOWMSG("couldn't open the streams");

        __set_errno_r(__clib4, __translate_io_error_to_errno(IoErr()));
        goto out;
    }

    D(("Launching [%s]", command));

    int asynch = TRUE; //FALSE

    fd_inherit = build_fd_inherit_spec(__clib4, -1, -1, -1);

    /* Open our end of the pipe before the program starts. A PIPE: that
       loses its last handle before a reader opens it is gone: a reader
       opened after a program that ended without writing anything would
       wait for ever instead of seeing end-of-file. This is done after
       build_fd_inherit_spec(), so the program does not inherit our end.
       O_CLOEXEC keeps it from the programs started later, also by other
       threads: a duplicate of it is a new reader or writer of the PIPE:,
       and opening one waits for ever once the program has ended. */
    pipe_fd = open(pipe_file_name, (type[0] == 'r' ? O_RDONLY : O_WRONLY | O_CREAT) | O_CLOEXEC, 0666);
    if (pipe_fd != -1) {
        result = fdopen(pipe_fd, type);
        if (result == NULL)
            close(pipe_fd);
    }
    if (result == NULL) {
        SHOWMSG("couldn't open our end of the pipe");

        if (fd_inherit != NULL)
            FreeVec(fd_inherit);
        goto out;
    }

    /* We need to mark this as a pipe */
    {
        struct iob *file = (struct iob *) result;
        struct fd *fd = __get_file_descriptor(__clib4, file->iob_Descriptor);
        fd->fd_Flags |= FDF_PIPE;
    }

    /* Now try to launch the program. */
    memset(&data, 0, sizeof(data));
    data.groupId = getgid();
    data.parentTask = FindTask(NULL);
    data.fdInherit = fd_inherit;
    if (__CLIB4->uuid)
        strncpy(data.parentUuid, __CLIB4->uuid, UUID4_LEN);

    status = SystemTags((STRPTR) command,
                        SYS_Input,          input,
                        SYS_Output,         output,
                        SYS_Error,          error, // <-- We have to block this with NIL:
                        NP_CloseError,      TRUE,
                        SYS_Asynch,         asynch,
                        SYS_UserShell,      TRUE,
                        NP_StackSize,       2024*1024,
                        NP_Name,            command,
                        NP_EntryCode,       spawnedProcessEnter,
                        NP_EntryData,       &data,
                        NP_ExitCode,        spawnedProcessExit,
                        NP_CopyVars,        TRUE,
                        NP_Child,           TRUE,
                        TAG_END);

    /* If launching the program returned -1 then it could not be started.
       We'll need to close the I/O streams we opened above. */

    if (status == -1) {
        if (data.fdInherit != NULL) {
            close_fd_inherit_spec_handles(data.fdInherit);
            FreeVec(data.fdInherit);
        }
        SHOWMSG("SystemTagList() failed");

        __set_errno_r(__clib4, __translate_io_error_to_errno(IoErr()));
        fclose(result);
        result = NULL;
        goto out;
    } else {
        SHOWMSG("SystemTags() call completed.");
        /*
         * If mode is set as P_NOWAIT we can retrieve process id calling IoErr()
         * just after SystemTags. In this case spawnv will return pid
         */
        ret = IoErr(); // This is our ProcessID;

        /* The child is in the list of children, where the stream is noted
           below, only once it has started; data has to stay until then too.
           Other children set SIGF_CHILD as well, childReady is this one's. */
        while (!data.childReady)
            Wait(SIGF_CHILD);

        /* Pipe write ends the child inherited: lets select()/poll() see end-of-file */
        __note_pipe_writer_child(__clib4, (uint32) ret, -1, -1, -1, TRUE);
    }

	/* If SYS_Asynch is FALSE, we need these. */
	if (asynch == FALSE) {
		Close(input);
		Close(output);
		// Close(error); ??
	}

    /* OK, the program is running. Once it terminates, it will automatically
       shut down the streams we opened for it. */
    input = output = error = BZERO;

    /* Add this pipe to the childrens list */
    addSpawnedChildrenPipeHandle(ret, result); //pid, pipe

out:

    if (command_copy != NULL)
        __free_r(__clib4, command_copy);

    if (input != BZERO)
        Close(input);

    if (output != BZERO)
        Close(output);

    if (error != BZERO)
        Close(error);

    RETURN(result);
    return (result);
}
