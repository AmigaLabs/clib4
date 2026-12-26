/*
 * $Id: unistd_spawnv.c,v 1.0 2021-01-21 18:26:47 clib4devs Exp $
*/

#ifndef _STDLIB_HEADERS_H
#include "stdlib_headers.h"
#endif /* _STDLIB_HEADERS_H */

#ifndef _UNISTD_HEADERS_H
#include "unistd_headers.h"
#endif /* _UNISTD_HEADERS_H */

#ifndef _STDIO_HEADERS_H
#include "stdio_headers.h"
#endif /* _STDIO_HEADERS_H */

#include "children.h"
#include "spawn_utils.h"

int
spawnv(int mode, const char *file, const char **argv) {
    int ret = -1;
    BOOL failed;
    char *arg_string = NULL;
    size_t arg_string_len = 0;
    size_t parameter_string_len = 0;
    struct name_translation_info path_nti;
    struct _clib4 *__clib4 = __CLIB4;
    char *fd_inherit = NULL;
    struct spawnData *data = NULL;

    if (mode != P_WAIT && mode != P_NOWAIT) {
        __set_errno(ENOSYS);
        return ret;
    }

    __set_errno(0);

    if (__clib4->__unix_path_semantics) {
        if (__translate_unix_to_amiga_command_name(&file, &path_nti) != 0) {
            __set_errno(EINVAL);
            return ret;
        }
    }

    parameter_string_len = get_arg_string_length((char *const *) argv);
    // if (parameter_string_len > _POSIX_ARG_MAX) {
    //     __set_errno(E2BIG);
    //     return ret;
    // }

    arg_string = __malloc_r(__clib4, parameter_string_len + 1);
    if (arg_string == NULL) {
        __set_errno(ENOMEM);
        return ret;
    }

    if (parameter_string_len > 0) {
        build_arg_string((char *const *) argv, &arg_string[arg_string_len]);
        arg_string_len += parameter_string_len;
    }

    /* Add a NUL, to be nice... */
    arg_string[arg_string_len] = '\0';

    int command_len = strlen(file) + 1 + arg_string_len + 1; // '\0'
    char *command = (char *) malloc(command_len);
    char process_name[32] = {0};
    snprintf(command, command_len, "%s %s", file, arg_string);
    snprintf(process_name, NAMELEN - 1, "Spawned Process #%d", __clib4->__children);

    D(("command : [%s]\n", command));

    struct Process *me = __clib4->self;
    // These will be closed, so we need duplicates :
    BPTR in = DupFileHandle(Input());
    BPTR out = DupFileHandle(Output());
    BPTR err = DupFileHandle(ErrorOutput());
    D(("Launching [%s]", command));

    fd_inherit = build_fd_inherit_spec(__clib4, -1, -1, -1);

    data = AllocVecTags(sizeof(*data), AVT_Type, MEMF_SHARED, TAG_DONE);
    if (data == NULL) {
        if (fd_inherit != NULL)
            FreeVec(fd_inherit);
        if (in)
            Close(in);
        if (out)
            Close(out);
        if (err)
            Close(err);
        free(command);
        __set_errno(ENOMEM);
        return -1;
    }
    data->groupId = getgid();
    data->parentTask = FindTask(NULL);
    data->parentUuid[0] = '\0';
    data->fdInherit = fd_inherit;
    /* With P_WAIT the result is the program's own: whether the child was
     * started is seen in childReady, so the structure stays here */
    data->freeData = (mode != P_WAIT);
    data->childReady = FALSE;
    if (__CLIB4->uuid)
        strncpy(data->parentUuid, __CLIB4->uuid, UUID4_LEN);

    ret = SystemTags(command,
                     SYS_Input, in,
                     SYS_Output, out,
                     SYS_Error, err,
                     /* As input and output, which only an asynchronous call closes */
                     SYS_CloseError, mode == P_WAIT ? FALSE : TRUE,
                     SYS_UserShell, TRUE,
                     SYS_Asynch, mode == P_WAIT ? FALSE : TRUE,
                     NP_EntryCode, spawnedProcessEnter,
                     NP_EntryData, data,
                     NP_ExitCode, spawnedProcessExit,
                     NP_CopyVars, TRUE,
                     NP_Name, process_name,
                     NP_Child, TRUE,
                     TAG_DONE);

    failed = (mode == P_WAIT) ? !data->childReady : ret != 0;
    if (failed) {
        int error = __translate_io_error_to_errno(IoErr());

        if (data->fdInherit != NULL) {
            close_fd_inherit_spec_handles(data->fdInherit);
            FreeVec(data->fdInherit);
        }
        FreeVec(data);
        /* SystemTags failed. Clean up file handle */
        if (in)
            Close(in);
        if (out)
            Close(out);
        if (err)
            Close(err);
        __set_errno(error);
        ret = -1;
    } else {
        /*
         * If mode is set as P_NOWAIT we can retrieve process id calling IoErr()
         * just after SystemTags. In this case spawnv will return pid
         */
        if (mode == P_NOWAIT) {
            ret = IoErr(); // This is our ProcessID;
            /* Pipe write ends the child inherited: lets select()/poll() see end-of-file */
            __note_pipe_writer_child(__clib4, (uint32) ret, -1, -1, -1, TRUE);
        } else {
            FreeVec(data);
            if (in)
                Close(in);
            if (out)
                Close(out);
            if (err)
                Close(err);
        }
    }
	free(command);

    return ret;
}