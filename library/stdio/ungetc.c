/*
 * $Id: stdio_ungetc.c,v 2.0 2025-01-01 00:00:00 clib4devs Exp $
 *
 * ungetc() puts the character in front of the read position of the stream's
 * buffer, so that every reader finds it first: the functions of the library
 * and the getc() macro of <stdio.h>, which reads the buffer in the program.
 * Any number of characters can be pushed back.
 */

#ifndef _STDIO_HEADERS_H
#include "stdio_headers.h"
#endif /* _STDIO_HEADERS_H */

/*
 * Put a byte in front of those that follow the buffer's contents. ungetc()
 * moves the last byte of a full buffer there, and __srefill() takes them
 * back when the buffer has been read.
 */
static int
keep_behind_buffer(struct iob *fp, unsigned char c) {
    unsigned char *base;

    if (!HASUB(fp)) {
        fp->_ub._base = fp->_ubuf;
        fp->_ub._size = 0;
    }

    if (fp->_ub._base != fp->_ubuf) {
        base = realloc(fp->_ub._base, (size_t) fp->_ub._size + 1);
        if (base == NULL)
            return -1;
        fp->_ub._base = base;
    } else if (fp->_ub._size == (int) sizeof(fp->_ubuf)) {
        base = malloc((size_t) fp->_ub._size + 1);
        if (base == NULL)
            return -1;
        memcpy(base, fp->_ubuf, (size_t) fp->_ub._size);
        fp->_ub._base = base;
    }

    memmove(fp->_ub._base + 1, fp->_ub._base, (size_t) fp->_ub._size);
    fp->_ub._base[0] = c;
    fp->_ub._size++;

    return 0;
}

int
ungetc(int c, FILE *stream) {
    return __ungetc_r(__CLIB4, c, stream);
}

int
__ungetc_r(struct _clib4 *__clib4, int c, FILE *stream) {
    struct iob *fp = (struct iob *) stream;
    int result = EOF;

    ENTER();

    if (stream == NULL) {
        __set_errno_r(__clib4, EFAULT);
        RETURN(result);
        return result;
    }

    /* Pushing back EOF is a no-op per C standard. */
    if (c == EOF) {
        RETURN(result);
        return result;
    }

    __flockfile_r(__clib4, stream);

    if (FLAG_IS_CLEAR(fp->iob_Flags, IOBF_IN_USE)) {
        SET_FLAG(fp->iob_Flags, IOBF_ERROR);
        __set_errno_r(__clib4, EBADF);
        goto out;
    }

    if (cantread(__clib4, fp)) {
        SET_FLAG(fp->iob_Flags, IOBF_ERROR);
        __set_errno_r(__clib4, EBADF);
        goto out;
    }

    /* Flush any pending write data before switching to read mode. */
    if (fp->iob_BufferWriteBytes > 0 && __sflush(__clib4, fp) != 0)
        goto out;

    if (fp->iob_Buffer == NULL)
        __smakebuf(__clib4, fp);

    if (fp->iob_Buffer == NULL || fp->iob_BufferSize <= 0) {
        __set_errno_r(__clib4, ENOMEM);
        goto out;
    }

    if (fp->iob_BufferPosition > 0) {
        /*
         * The usual case, a character that was just read: step back. The
         * byte is stored only if it is another one. A buffer that was
         * changed no longer shows the file, and IOBF_UNGETC tells fseek()
         * not to move inside it. (After a read that went past the buffer,
         * fread() has emptied it, so the position is 0 and this is not
         * the case taken.)
         */
        fp->iob_BufferPosition--;
        if (fp->iob_Buffer[fp->iob_BufferPosition] != (unsigned char) c) {
            fp->iob_Buffer[fp->iob_BufferPosition] = (unsigned char) c;
            SET_FLAG(fp->iob_Flags, IOBF_UNGETC);
        }
    } else {
        /*
         * No room in front of the read position: move the unread bytes up
         * by one. If the buffer is full, its last byte waits behind it.
         */
        off_t unread = fp->iob_BufferReadBytes;

        if (unread >= fp->iob_BufferSize) {
            unread = fp->iob_BufferSize - 1;
            if (keep_behind_buffer(fp, fp->iob_Buffer[unread]) < 0) {
                __set_errno_r(__clib4, ENOMEM);
                goto out;
            }
        }

        if (unread > 0)
            memmove(fp->iob_Buffer + 1, fp->iob_Buffer, (size_t) unread);

        fp->iob_Buffer[0] = (unsigned char) c;
        fp->iob_BufferReadBytes = unread + 1;
        SET_FLAG(fp->iob_Flags, IOBF_UNGETC);
    }

    CLEAR_FLAG(fp->iob_Flags, IOBF_EOF_REACHED);
    result = (c & 0xFF);

out:
    __funlockfile_r(__clib4, stream);

    RETURN(result);
    return result;
}
