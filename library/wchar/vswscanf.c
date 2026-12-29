/*
 * $Id: wchar_vswscanf.c,v 1.0 2022-03-04 16:29:27 clib4devs Exp $
*/

#ifndef _STDIO_HEADERS_H
#include "stdio_headers.h"
#endif /* _STDIO_HEADERS_H */

#ifndef _WCHAR_HEADERS_H
#include "wchar_headers.h"
#endif /* _WCHAR_HEADERS_H */

int
vswscanf(const wchar_t *s, const wchar_t *format, va_list arg) {
    struct iob string_iob;
    int result = EOF;
    size_t size = wcslen(s) * sizeof (wchar_t);
    char buffer[size];
    char tmp[8];
    mbstate_t state;
    size_t pos = 0;
    int saved_errno = errno;

    ENTER();

    SHOWWSTRING(s);
    SHOWWSTRING(format);

    assert(s != NULL && format != NULL);

    __check_abort();

    if (format == NULL || s == NULL) {
        SHOWMSG("invalid parameters");

        __set_errno(EFAULT);
        goto out;
    }
    /* A character that the locale does not have must not end the input, which
       may go on with what the format asks for. */
    memset(buffer, 0, size);
    memset(&state, 0, sizeof(state));
    for (; *s != L'\0'; s++) {
        size_t bytes = wcrtomb(tmp, *s, &state);

        if (bytes == (size_t) -1) {
            tmp[0] = '?';
            bytes = 1;
        }
        if (bytes > size - pos)
            break;
        memcpy(buffer + pos, tmp, bytes);
        pos += bytes;
    }
    __set_errno(saved_errno);
    __initialize_iob(&string_iob,
                     __sscanf_hook_entry,
                     NULL,
                     buffer,
                     size,
                     -1,
                     -1,
                     IOBF_IN_USE | IOBF_READ | IOBF_BUFFER_MODE_FULL | IOBF_INTERNAL,
                     NULL);

    string_iob.iob_BufferReadBytes = string_iob.iob_BufferSize;

    result = vfwscanf((FILE * ) & string_iob, format, arg);

    /* What was pushed back past the buffer is kept in memory of its own,
       and nobody closes this stream. */
    if (HASUB(&string_iob))
        FREEUB(__CLIB4, &string_iob);

out:
    RETURN(result);
    return result;
}