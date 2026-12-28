/*
 * $Id: stdio_swsetup.c,v 1.0 2025-01-01 00:00:00 clib4devs Exp $
 *
 * Prepare a FILE stream for writing (newlib-inspired).
 * Called before any write operation to ensure the stream is in write mode.
 */

#ifndef _STDIO_HEADERS_H
#include "stdio_headers.h"
#endif /* _STDIO_HEADERS_H */

/****************************************************************************/

/*
 * The descriptor is ahead of the stream by the read data not yet taken
 * (and the bytes pushed back with ungetc()): move it back to the stream's
 * position, where the write has to go (C11 7.21.5.3). A stream that cannot
 * seek (a pipe, a console) keeps writing where its descriptor is.
 * Returns 0 if the descriptor is at the stream's position now.
 */
static int
swsetup_seek_back(struct _clib4 *__clib4, struct iob *fp) {
    fpos_t back = 0;
    int result = -1;

    if (READABLE_BYTES(fp) > 0)
        back += READABLE_BYTES(fp);
    if (HASUB(fp))
        back += fp->_ub._size;
    if (back == 0)
        return 0;

    if (fp->_seek != NULL) {
        fpos_t pos = fp->_seek(fp->_cookie, -back, SEEK_CUR);
        if (pos != (fpos_t) -1) {
            fp->_offset = pos;
            SET_FLAG(fp->iob_Flags, IOBF_OFF);
            result = 0;
        }
    } else if (fp->iob_Action != NULL) {
        struct file_action_message fam;

        fam.fam_Action = file_action_seek;
        fam.fam_Offset = (int64_t) -back;
        fam.fam_Mode = SEEK_CUR;
        fam.fam_Error = OK;
        if ((*fp->iob_Action)(__clib4, fp, &fam) != (int64_t) -1 && fam.fam_Error == OK)
            result = 0;
    }

    return result;
}

/* Where the descriptor is, or -1. */
static int64_t
swsetup_position(struct _clib4 *__clib4, struct iob *fp) {
    int64_t result = -1;

    if (fp->_seek != NULL) {
        fpos_t pos = fp->_seek(fp->_cookie, 0, SEEK_CUR);
        if (pos != (fpos_t) -1)
            result = (int64_t) pos;
    } else if (fp->iob_Action != NULL) {
        struct file_action_message fam;
        int64_t pos;

        fam.fam_Action = file_action_seek;
        fam.fam_Offset = 0;
        fam.fam_Mode = SEEK_CUR;
        fam.fam_Error = OK;
        pos = (int64_t) (*fp->iob_Action)(__clib4, fp, &fam);
        if (pos != (int64_t) -1 && fam.fam_Error == OK)
            result = pos;
    }

    return result;
}

/*
 * fflush(stream) and fclose() of a stream that was read from: POSIX has the
 * descriptor's offset set to the stream's position, so that whoever shares
 * the open file goes on where the stream stopped, not where its buffer
 * ended. The data read ahead, and anything pushed back, is dropped. A stream
 * that cannot seek keeps what it has.
 *
 * Not every handler says that it cannot seek: NIL: and some pipes answer
 * position 0 for every question. A file that was read from is at least as
 * far as what the stream still holds of it, so a position before that is
 * taken for such an answer, and nothing is dropped.
 */
void
__sreadsync(struct _clib4 *__clib4, struct iob *fp) {
    int saved_errno;
    int64_t held;

    if (fp->iob_BufferWriteBytes > 0 || FLAG_IS_SET(fp->iob_Flags, IOBF_STR))
        return;

    if (READABLE_BYTES(fp) <= 0 && !HASUB(fp))
        return;

    saved_errno = __get_errno();

    held = READABLE_BYTES(fp) > 0 ? (int64_t) READABLE_BYTES(fp) : 0;
    if (HASUB(fp))
        held += fp->_ub._size;

    if (swsetup_position(__clib4, fp) >= held && swsetup_seek_back(__clib4, fp) == 0) {
        fp->iob_BufferReadBytes = 0;
        fp->iob_BufferPosition = 0;

        if (HASUB(fp))
            FREEUB(__clib4, fp);
        CLEAR_FLAG(fp->iob_Flags, IOBF_UNGETC);
    }

    __set_errno(saved_errno);
}

/*
 * __swsetup — Prepare a stream for writing.
 *
 * Checks that writing is allowed, flushes any pending read data,
 * and ensures a buffer is allocated (lazy via __smakebuf).
 *
 * Returns 0 on success, EOF on error.
 */
int
__swsetup(struct _clib4 *__clib4, struct iob *fp) {
    ENTER();

    /* Check that we can write to this stream */
    if (cantwrite(__clib4, fp)) {
        __set_errno(EBADF);
        SET_FLAG(fp->iob_Flags, IOBF_ERROR);
        RETURN(EOF);
        return EOF;
    }

    /*
     * If there's read data in the buffer, discard it. The file is already
     * past what was not read yet, and past what ungetc() put back: take it
     * back there, or the write would land further on. fseek() within the
     * buffer does not move the file either. What cannot seek (a console, a
     * pipe) has no place to go back to.
     */
    if (fp->iob_BufferReadBytes > 0 || HASUB(fp)) {
        int saved_errno = *__errno_r(__clib4);

        swsetup_seek_back(__clib4, fp);
        __set_errno_r(__clib4, saved_errno);
    }

    if (fp->iob_BufferReadBytes > 0) {
        fp->iob_BufferReadBytes = 0;
        fp->iob_BufferPosition = 0;
    }

    /* Discard what ungetc() left behind the buffer */
    if (HASUB(fp))
        FREEUB(__clib4, fp);
    CLEAR_FLAG(fp->iob_Flags, IOBF_UNGETC);

    /* Clear EOF flag — writing resets it */
    CLEAR_FLAG(fp->iob_Flags, IOBF_EOF_REACHED);

    /* Ensure we have a buffer (lazy allocation) */
    if (fp->iob_Buffer == NULL) {
        __smakebuf(__clib4, fp);
    }

    /* Reset write position if not already writing */
    /* (num_write_bytes tracks how much has been written into the buffer) */

    RETURN(0);
    return 0;
}
