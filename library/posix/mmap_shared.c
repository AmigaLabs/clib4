/*
 * $Id: mmap_shared.c,v 1.0 2026-12-11 00:00:00 clib4devs Exp $
 *
 * MAP_SHARED mappings of files, shared between programs.
 *
 * Every program runs in the same address space, so a mapping is shared by
 * handing each program that maps the same part of the same file the same
 * memory. The mappings live in a system-wide list behind a public semaphore,
 * keyed by the file (the file system's port and the file's object id, as
 * st_dev and st_ino give them), the offset and the length; each one counts
 * the programs that have it. It is written to the file when the last one that
 * mapped it with PROT_WRITE unmaps it, and freed when the last one does.
 *
 * Only a mapping of the same offset and length is shared: two programs that
 * map overlapping but different parts of a file each get their own copy.
 */

#ifndef _UNISTD_HEADERS_H
#include "unistd_headers.h"
#endif /* _UNISTD_HEADERS_H */

#ifndef _STDLIB_MEMORY_H
#include "stdlib_memory.h"
#endif

#include <sys/mman.h>
#include <sys/stat.h>
#include <proto/exec.h>
#include <exec/memory.h>
#include "mmap_internal.h"

#define SHARED_MAP_SEMAPHORE_NAME "clib4 shared file mappings"

struct SharedMapSemaphore {
    struct SignalSemaphore sms_Semaphore;
    UWORD sms_Size;             /* Size of this data structure (may grow) */
    struct MinList sms_Maps;    /* struct SharedMapNode */
};

struct SharedMapNode {
    struct MinNode smn_Node;
    dev_t smn_Dev;
    ino_t smn_Ino;
    off_t smn_Offset;
    size_t smn_Length;
    void *smn_Block;            /* AllocVecTags'd, MMAP_PAGE_SIZE before smn_Data */
    void *smn_Data;             /* what mmap() returns */
    int smn_Users;              /* programs that have it mapped */
    int smn_Writers;            /* those of them that mapped it with PROT_WRITE */
};

static struct SharedMapSemaphore *
obtain_shared_map_semaphore(void) {
    struct SharedMapSemaphore *sms, *mine;
    char *name;

    /* Allocated first, so that no memory is allocated in Forbid(). */
    name = AllocVecTags(sizeof(SHARED_MAP_SEMAPHORE_NAME), AVT_Type, MEMF_SHARED, TAG_END);
    mine = NULL;
    if (name != NULL) {
        strcpy(name, SHARED_MAP_SEMAPHORE_NAME);
        mine = AllocSysObjectTags(ASOT_SEMAPHORE,
                                  ASOSEM_Size, sizeof(*mine),
                                  ASOSEM_Name, name,
                                  ASOSEM_Public, FALSE,
                                  ASOSEM_Pri, 1,
                                  TAG_END);
    }

    Forbid();
    sms = (struct SharedMapSemaphore *) FindSemaphore((STRPTR) SHARED_MAP_SEMAPHORE_NAME);
    if (sms == NULL && mine != NULL) {
        mine->sms_Size = sizeof(*mine);
        NewList((struct List *) &mine->sms_Maps);
        AddSemaphore(&mine->sms_Semaphore);
        sms = mine;
        mine = NULL;
        name = NULL;
    }
    Permit();

    if (mine != NULL)
        FreeSysObject(ASOT_SEMAPHORE, mine);
    FreeVec(name);

    if (sms != NULL && sms->sms_Size < sizeof(*sms))
        sms = NULL;
    if (sms != NULL)
        ObtainSemaphore(&sms->sms_Semaphore);

    return sms;
}

static struct SharedMapNode *
find_shared_map(struct SharedMapSemaphore *sms, dev_t dev, ino_t ino, off_t offset, size_t length) {
    struct SharedMapNode *smn;

    for (smn = (struct SharedMapNode *) sms->sms_Maps.mlh_Head;
         smn->smn_Node.mln_Succ != NULL;
         smn = (struct SharedMapNode *) smn->smn_Node.mln_Succ) {
        if (smn->smn_Dev == dev && smn->smn_Ino == ino &&
            smn->smn_Offset == offset && smn->smn_Length == length)
            return smn;
    }
    return NULL;
}

static struct SharedMapNode *
find_shared_map_by_data(struct SharedMapSemaphore *sms, void *data) {
    struct SharedMapNode *smn;

    for (smn = (struct SharedMapNode *) sms->sms_Maps.mlh_Head;
         smn->smn_Node.mln_Succ != NULL;
         smn = (struct SharedMapNode *) smn->smn_Node.mln_Succ) {
        if (smn->smn_Data == data)
            return smn;
    }
    return NULL;
}

/* Write a mapping to its file through one of the caller's descriptors. */
static int
write_back(int fd, off_t offset, const void *data, size_t length) {
    off_t saved;
    ssize_t written;

    if (fd < 0)
        return 0;

    saved = lseek(fd, 0, SEEK_CUR);
    if (lseek(fd, offset, SEEK_SET) < 0)
        return -1;
    written = write(fd, data, length);
    lseek(fd, saved, SEEK_SET);

    return written == (ssize_t) length ? 0 : -1;
}

/* mmap() of a file with MAP_SHARED. dfd is the caller's own duplicate of
 * the descriptor. Returns the mapping, or MAP_FAILED with errno set. */
void *
__mmap_shared(int dfd, off_t offset, size_t length, int prot) {
    struct SharedMapSemaphore *sms;
    struct SharedMapNode *smn;
    struct mmap_header *hdr;
    struct stat st;
    void *block = NULL;
    void *result = MAP_FAILED;

    if (fstat(dfd, &st) != 0)
        return MAP_FAILED;

    sms = obtain_shared_map_semaphore();
    if (sms == NULL) {
        __set_errno(ENOMEM);
        return MAP_FAILED;
    }

    smn = find_shared_map(sms, st.st_dev, st.st_ino, offset, length);
    if (smn != NULL) {
        smn->smn_Users++;
        if (prot & PROT_WRITE)
            smn->smn_Writers++;
        result = smn->smn_Data;
        goto out;
    }

    smn = AllocVecTags(sizeof(*smn), AVT_Type, MEMF_SHARED, AVT_ClearWithValue, 0, TAG_END);
    block = AllocVecTags(MMAP_PAGE_SIZE + length,
                         AVT_Type, MEMF_SHARED,
                         AVT_Alignment, MMAP_PAGE_SIZE,
                         AVT_ClearWithValue, 0,
                         TAG_END);
    if (smn == NULL || block == NULL) {
        __set_errno(ENOMEM);
        goto fail;
    }

    smn->smn_Data = (char *) block + MMAP_PAGE_SIZE;
    if (lseek(dfd, offset, SEEK_SET) < 0 || read(dfd, smn->smn_Data, length) < 0) {
        __set_errno(EIO);
        goto fail;
    }

    /* The header in front of the data says MAP_SHARED with no descriptor:
     * the descriptors belong to the programs, which write the mapping back
     * themselves (msync, munmap). */
    hdr = (struct mmap_header *) ((char *) smn->smn_Data - sizeof(*hdr));
    hdr->magic = MMAP_MAGIC;
    hdr->alloc_base = block;
    hdr->fd = -1;
    hdr->offset = offset;
    hdr->length = length;
    hdr->flags = MAP_SHARED;
    hdr->prot = prot;
    hdr->exec_alloc = 0;

    smn->smn_Dev = st.st_dev;
    smn->smn_Ino = st.st_ino;
    smn->smn_Offset = offset;
    smn->smn_Length = length;
    smn->smn_Block = block;
    smn->smn_Users = 1;
    smn->smn_Writers = (prot & PROT_WRITE) != 0;
    AddTail((struct List *) &sms->sms_Maps, (struct Node *) smn);

    result = smn->smn_Data;
    goto out;

fail:
    FreeVec(block);
    FreeVec(smn);
out:
    ReleaseSemaphore(&sms->sms_Semaphore);
    return result;
}

/* The caller no longer has the mapping at data. The last writable one writes
 * it to the file through fd: those left cannot change it, and their
 * descriptors may be read-only. The last one of all frees it. Returns 0 if
 * data is not a shared mapping. */
int
__mmap_shared_release(void *data, int fd, int writable) {
    struct SharedMapSemaphore *sms;
    struct SharedMapNode *smn;

    sms = obtain_shared_map_semaphore();
    if (sms == NULL)
        return 0;

    smn = find_shared_map_by_data(sms, data);
    if (smn != NULL && writable && --smn->smn_Writers == 0)
        write_back(fd, smn->smn_Offset, smn->smn_Data, smn->smn_Length);
    if (smn != NULL && --smn->smn_Users == 0) {
        Remove((struct Node *) smn);
        ((struct mmap_header *) ((char *) smn->smn_Data - sizeof(struct mmap_header)))->magic = 0;
        FreeVec(smn->smn_Block);
        FreeVec(smn);
    }

    ReleaseSemaphore(&sms->sms_Semaphore);
    return smn != NULL;
}

/* msync() of a shared mapping, through the descriptor of a writable mapping
 * of the caller's. Returns 1 and sets *result if data is a shared mapping. */
int
__mmap_shared_sync(void *data, size_t length, int fd, int *result) {
    struct SharedMapSemaphore *sms;
    struct SharedMapNode *smn;

    sms = obtain_shared_map_semaphore();
    if (sms == NULL)
        return 0;

    smn = find_shared_map_by_data(sms, data);
    if (smn != NULL) {
        if (length > smn->smn_Length)
            length = smn->smn_Length;
        *result = write_back(fd, smn->smn_Offset, data, length);
    }

    ReleaseSemaphore(&sms->sms_Semaphore);
    return smn != NULL;
}

/* A file was cut to size bytes: what its shared mappings hold past the new
 * end is gone, and reads as zeros if the file grows again. */
void
__mmap_shared_truncated(int fd, off_t size) {
    struct SharedMapSemaphore *sms;
    struct SharedMapNode *smn;
    struct stat st;
    void *found;

    /* Nothing to do if no program has ever shared a mapping. */
    Forbid();
    found = FindSemaphore((STRPTR) SHARED_MAP_SEMAPHORE_NAME);
    Permit();
    if (found == NULL || fstat(fd, &st) != 0)
        return;

    sms = obtain_shared_map_semaphore();
    if (sms == NULL)
        return;

    for (smn = (struct SharedMapNode *) sms->sms_Maps.mlh_Head;
         smn->smn_Node.mln_Succ != NULL;
         smn = (struct SharedMapNode *) smn->smn_Node.mln_Succ) {
        if (smn->smn_Dev != st.st_dev || smn->smn_Ino != st.st_ino)
            continue;
        if (size <= smn->smn_Offset)
            memset(smn->smn_Data, 0, smn->smn_Length);
        else if (size < smn->smn_Offset + (off_t) smn->smn_Length)
            memset((char *) smn->smn_Data + (size - smn->smn_Offset), 0,
                   smn->smn_Length - (size_t) (size - smn->smn_Offset));
    }

    ReleaseSemaphore(&sms->sms_Semaphore);
}
