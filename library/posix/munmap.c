/*
 * $Id: mman_munmap.c,v 1.1 2026-04-15 00:00:00 clib4devs Exp $
*/

#ifndef _UNISTD_HEADERS_H
#include "unistd_headers.h"
#endif /* _UNISTD_HEADERS_H */

#ifndef _STDLIB_MEMORY_H
#include "stdlib_memory.h"
#endif

#include <sys/mman.h>
#include <proto/exec.h>
#include "mmap_internal.h"

/*
 * Remove and return the tracking record for user_ptr from the global list.
 * All shared mappings of one range have the same address, so nothing tells
 * which of them the caller means. The read-only ones go first, so that the
 * descriptor of a writable one is there as long as the range is mapped;
 * *writer_fd is that descriptor if a read-only one was taken, else -1.
 * Caller must NOT hold the memory mutex when calling this function.
 * It acquires and releases the mutex internally.
 * Returns NULL if no record is found (not one of our mappings).
 */
static struct mmap_record *
__mmap_record_take(void *user_ptr, int *writer_fd)
{
    struct mmap_record * volatile *pp;
    struct mmap_record * volatile *reader = NULL;
    struct mmap_record * volatile *writer = NULL;
    struct mmap_record *rec = NULL;
    struct _clib4 *__clib4 = __CLIB4;

    __memory_lock(__clib4);
    for (pp = &__mmap_records; *pp != NULL; pp = &(*pp)->next) {
        if ((*pp)->user_ptr != user_ptr)
            continue;
        if ((*pp)->writable) {
            if (writer == NULL)
                writer = pp;
        } else if (reader == NULL)
            reader = pp;
    }
    *writer_fd = reader != NULL && writer != NULL ? (*writer)->fd : -1;
    pp = reader != NULL ? reader : writer;
    if (pp != NULL) {
        rec = *pp;
        *pp = rec->next;
    }
    __memory_unlock(__clib4);

    return rec;
}

int
munmap(void *map, size_t length) {
    ENTER();

    SHOWPOINTER(map);
    SHOWVALUE(length);

    if (map == NULL || map == MAP_FAILED) {
        __set_errno(EINVAL);
        RETURN(-1);
        return -1;
    }

    /*
     * Look up the pointer in our authoritative tracking list first.
     * This is safe even if the in-page header has been corrupted or
     * is a false positive (file content matching MMAP_MAGIC).
     */
    int writer_fd;
    struct mmap_record *rec = __mmap_record_take(map, &writer_fd);
    if (rec && rec->shared) {
        int result;

        /* The caller may have meant the writable one */
        if (writer_fd >= 0)
            __mmap_shared_sync(map, (size_t)-1, writer_fd, &result);
        __mmap_shared_release(map, rec->fd, rec->writable);
        close(rec->fd);
        FreeVec(rec);
        RETURN(0);
        return 0;
    }
    if (rec) {
        /*
         * Still try to use the in-page header for MAP_SHARED write-back
         * (read-only access — no risk of acting on a corrupted alloc_base).
         */
        struct mmap_header *hdr = __mmap_get_header(map);
        if (hdr != NULL) {
            __mmap_writeback(hdr, map, hdr->length);
            hdr->magic = 0; /* Invalidate to catch double-munmap early */
        }

        /* Close the dup()'d file descriptor stored in the record */
        if (rec->fd >= 0)
            close(rec->fd);

        /* Free the backing allocation — always via FreeVec() since mmap()
         * now allocates all backing blocks (both MEMF_SHARED and
         * MEMF_EXECUTABLE) with AllocVecTags() directly. */
        FreeVec(rec->alloc_base);

        /* Release the tracking record itself */
        FreeVec(rec);

        RETURN(0);
        return 0;
    }

    /*
     * Not in our tracking list — not a mapping we allocated.
     * Do NOT call free(map): the pointer is not from our allocator and
     * calling free() on it would corrupt the heap.
     * Return success silently (the pointer was already unmapped or was
     * never from mmap()).
     */
    RETURN(0);
    return 0;
}

/*
 * Walk the entire __mmap_records list and release every live mapping.
 * Called from the process exit path (call_main's out: label) to ensure
 * that mmap() allocations not explicitly munmap()'d do not leak
 * AllocVecTags blocks, dup()'d file descriptors, or tracking records.
 *
 * This function does NOT hold the memory mutex across the whole loop:
 * it atomically splices out the entire list in one locked operation,
 * then releases each entry without the lock held (avoiding potential
 * deadlocks if close() or FreeVec() internally acquire other locks).
 */
void
__mmap_cleanup_all(void)
{
    struct _clib4 *__clib4 = __CLIB4;
    struct mmap_record *list;

    /* Atomically take ownership of the whole list */
    __memory_lock(__clib4);
    list = (struct mmap_record *)__mmap_records;
    __mmap_records = NULL;
    __memory_unlock(__clib4);

    while (list) {
        struct mmap_record *rec = list;
        list = rec->next;

        /*
         * Do NOT touch the in-page mmap_header here.
         *
         * The header lives in the mapping's first page (user_ptr - hdr size).
         * For PROT_EXEC mappings (exec_alloc), SpiderMonkey's JIT may have
         * transitioned those pages to read-execute (no write) via mprotect /
         * ReprotectRegion.  Writing hdr->magic = 0 into a read-only page
         * raises a DSI, which on AmigaOS 4 crashes the exiting task.  Because
         * the process is terminating, MAP_SHARED file write-back is pointless
         * anyway — the record carries everything we need (alloc_base, fd) to
         * release the resources without reading or writing the mapping itself.
         */
        if (rec->shared) {
            /* the mapping may still be another program's */
            __mmap_shared_release(rec->user_ptr, rec->fd, rec->writable);
            close(rec->fd);
            FreeVec(rec);
            continue;
        }

        if (rec->fd >= 0)
            close(rec->fd);

        FreeVec(rec->alloc_base);
        FreeVec(rec);
    }
}