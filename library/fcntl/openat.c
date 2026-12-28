/*
 * $Id: fcntl_openat.c,v 1.0 2022-08-10 12:04:22 clib4devs Exp $
*/

#ifndef _UNISTD_HEADERS_H
#include "unistd_headers.h"
#endif /* _UNISTD_HEADERS_H */

#ifndef _STRING_HEADERS_H
#include "string_headers.h"
#endif /* _STRING_HEADERS_H */

#ifndef _FCNTL_HEADERS_H
#include "fcntl_headers.h"
#endif /* _FCNTL_HEADERS_H */

int
openat(int fd, const char *filename, int flags, ...) {
    mode_t mode = 0;
    struct name_translation_info path_name_nti;
    BOOL absolute = FALSE;
    int result = -1;
    struct _clib4 *__clib4 = __CLIB4;

    if (filename == NULL) {
        __set_errno (EINVAL);
        goto out;
    }

    /* Check for relative path */
    if (__clib4->__unix_path_semantics) {
        if (filename[0] == '/')
            absolute = TRUE;

        if (__translate_unix_to_amiga_path_name(&filename, &path_name_nti) != 0)
            goto out;
    }
    else {
        if (strchr(filename, ':') != NULL)
            absolute = TRUE;
    }

    if (flags & O_CREAT) {
        va_list ap;
        va_start(ap, flags);
        mode = va_arg(ap, mode_t);
        va_end(ap);
    }
    if (absolute || fd == AT_FDCWD)
        return open(filename, flags, mode);
    else {
        struct stat st;
        if (fstat(fd, &st) < 0) {
            goto out;
        }

        /* Check if fd is a directory */
        if (!S_ISDIR (st.st_mode)) {
            __set_errno(ENOTDIR);
            goto out;
        }

        /* Get the file descriptor */
        struct fd *fd1 = __get_file_descriptor(__clib4, fd);
        if (fd1 == NULL) {
            __set_errno(EBADF);
            goto out;
        }

        /* The full name of the directory the descriptor holds a lock on,
           and the name given below it. The name open() was given for the
           directory does not matter any more: its string can be gone, and
           a relative one means something else after chdir(). It starts with
           the device's name, as two volumes can have the same one. */
        char filename_complete[MAXPATHLEN + 1];
        size_t length;
        BOOL named;

        __fd_lock(fd1);
        named = DevNameFromLock(__resolve_fd_file(fd1), filename_complete, sizeof(filename_complete), DN_FULLPATH);
        __fd_unlock(fd1);

        if (!named) {
            __set_errno(__translate_io_error_to_errno(IoErr()));
            goto out;
        }

        length = strlen(filename_complete);
        if (length + 1 + strlen(filename) >= sizeof(filename_complete)) {
            __set_errno(ENAMETOOLONG);
            goto out;
        }

        /* No '/' after the ':' of a volume */
        if (length > 0 && filename_complete[length - 1] != ':')
            filename_complete[length++] = '/';
        strcpy(filename_complete + length, filename);

        result = open(filename_complete, flags, mode);
    }
out:

    return result;
}

