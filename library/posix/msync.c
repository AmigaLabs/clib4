/*
 * $Id: mman_mmap.c,v 1.0 2021-01-18 20:17:27 clib4devs Exp $
*/

#ifndef _UNISTD_HEADERS_H
#include "unistd_headers.h"
#endif /* _UNISTD_HEADERS_H */

#include <sys/mman.h>
#include "mmap_internal.h"

int msync(void *addr, size_t len, int flags) {
    (void)(flags);

    ENTER();

    SHOWPOINTER(addr);
    SHOWVALUE(len);
    SHOWVALUE(flags);

    if (addr == NULL) {
        __set_errno(EINVAL);
        RETURN(-1);
        return -1;
    }

    /* A shared mapping is written through this program's own descriptor. */
    {
        struct _clib4 *__clib4 = __CLIB4;
        struct mmap_record *rec;
        int fd = -1, ret = 0;

        __memory_lock(__clib4);
        for (rec = (struct mmap_record *) __mmap_records; rec != NULL; rec = rec->next) {
            if (rec->shared && rec->user_ptr == addr) {
                fd = rec->fd;
                break;
            }
        }
        __memory_unlock(__clib4);
        if (fd >= 0 && __mmap_shared_sync(addr, len, fd, &ret)) {
            RETURN(ret);
            return ret;
        }
    }

    struct mmap_header *hdr = __mmap_get_header(addr);
    if (hdr) {
        int ret = __mmap_writeback(hdr, addr, len);
        RETURN(ret);
        return ret;
    }

    /* No tracking header found - could be a legacy mapping or plain memory.
     * Return success for backward compatibility. */
    RETURN(0);
    return 0;
}