/*
 * $Id: stdio_delete_object.c,v 1.0 2026-12-20 12:00:00 clib4devs Exp $
*/

#ifndef _STDIO_HEADERS_H
#include "stdio_headers.h"
#endif /* _STDIO_HEADERS_H */

/*
 * POSIX: whether a directory entry can be removed or replaced depends on
 * the permissions of the directory that holds it, not on the entry's own
 * mode: unlink() of a 0444 file and rmdir() of a 0555 or mode 0 directory
 * work. chmod() maps a missing owner write bit onto the AmigaOS delete
 * protection bit, which Delete() and Rename() honour. These two functions
 * clear that bit when the call fails on it and the entry is also write
 * protected (as chmod() leaves it), and try once more.
 */

/* Clear the delete protection of "name". Returns its old protection bits,
   or -1 if they could not be read or changed. */
static LONG
clear_delete_protection(CONST_STRPTR name) {
    struct ExamineData *ed;
    LONG protection;

    ed = ExamineObjectTags(EX_StringNameInput, name, TAG_DONE);
    if (ed == NULL)
        return -1;

    protection = (LONG) ed->Protection;
    FreeDosObject(DOS_EXAMINEDATA, ed);

    /* chmod() sets the delete protection only together with the write
       protection. A writable entry that is delete protected was protected
       on purpose (Protect, or a program), so that is honoured. */
    if (FLAG_IS_CLEAR(protection, EXDF_NO_WRITE))
        return -1;

    if (SetProtection(name, protection & ~EXDF_NO_DELETE) == DOSFALSE)
        return -1;

    return protection;
}

/* Delete(), but an entry that is only delete protected is deleted too.
   Returns DOSTRUE or DOSFALSE with IoErr() set, like Delete(). */
LONG
__delete_object(CONST_STRPTR name) {
    LONG protection;
    LONG error;

    if (Delete(name) != DOSFALSE)
        return DOSTRUE;

    if (IoErr() != ERROR_DELETE_PROTECTED)
        return DOSFALSE;

    protection = clear_delete_protection(name);
    if (protection == -1) {
        SetIoErr(ERROR_DELETE_PROTECTED);
        return DOSFALSE;
    }

    if (Delete(name) != DOSFALSE)
        return DOSTRUE;

    /* Put the protection back if the entry is still there. */
    error = IoErr();
    SetProtection(name, protection);
    SetIoErr(error);

    return DOSFALSE;
}

/* Rename(), but a delete protected source is renamed too; it keeps its
   protection under the new name. Returns DOSTRUE or DOSFALSE with IoErr()
   set, like Rename(). */
LONG
__rename_object(CONST_STRPTR old_name, CONST_STRPTR new_name) {
    LONG protection;
    LONG error;

    if (Rename(old_name, new_name) != DOSFALSE)
        return DOSTRUE;

    if (IoErr() != ERROR_DELETE_PROTECTED)
        return DOSFALSE;

    protection = clear_delete_protection(old_name);
    if (protection == -1) {
        SetIoErr(ERROR_DELETE_PROTECTED);
        return DOSFALSE;
    }

    if (Rename(old_name, new_name) != DOSFALSE) {
        SetProtection(new_name, protection);
        return DOSTRUE;
    }

    error = IoErr();
    SetProtection(old_name, protection);
    SetIoErr(error);

    return DOSFALSE;
}

/* The type of an entry: 1 a directory, 0 something else, -1 not found. */
static int
entry_is_directory(CONST_STRPTR name) {
    struct ExamineData *ed;
    int result;

    ed = ExamineObjectTags(EX_StringNameInput, name, TAG_DONE);
    if (ed == NULL)
        return -1;

    result = EXD_IS_DIRECTORY(ed) ? 1 : 0;
    FreeDosObject(DOS_EXAMINEDATA, ed);

    return result;
}

/*
 * rename() as POSIX describes it: an existing new_name is replaced. Unlike
 * POSIX this is not atomic, as AmigaOS has no such call. The old entry is
 * first renamed aside, in the same directory, then old_name takes its name,
 * and only then is the old entry deleted, so a failure at any step puts
 * everything back as it was. Returns 0, or an errno value.
 */
int
__replace_object(CONST_STRPTR old_name, CONST_STRPTR new_name) {
    int old_is_dir, new_is_dir;
    BPTR old_lock, new_lock;
    BOOL same;
    STRPTR aside;
    size_t size;
    LONG error;

    if (__rename_object(old_name, new_name) != DOSFALSE)
        return 0;

    error = IoErr();
    if (error != ERROR_OBJECT_EXISTS)
        return __translate_access_io_error_to_errno(error);

    /* Two names of the same file: nothing to do. */
    old_lock = Lock(old_name, SHARED_LOCK);
    new_lock = Lock(new_name, SHARED_LOCK);
    same = (old_lock != BZERO && new_lock != BZERO && SameLock(old_lock, new_lock) == LOCK_SAME);
    UnLock(old_lock);
    UnLock(new_lock);
    if (same)
        return 0;

    old_is_dir = entry_is_directory(old_name);
    new_is_dir = entry_is_directory(new_name);
    if (old_is_dir < 0 || new_is_dir < 0)
        return ENOENT;
    if (new_is_dir && !old_is_dir)
        return EISDIR;
    if (!new_is_dir && old_is_dir)
        return ENOTDIR;

    size = strlen(new_name) + 16;
    aside = AllocVecTags(size, AVT_Type, MEMF_PRIVATE, TAG_DONE);
    if (aside == NULL)
        return ENOMEM;
    snprintf(aside, size, "%s.%08lx~", new_name, (unsigned long) FindTask(NULL));

    if (__rename_object(new_name, aside) == DOSFALSE) {
        error = IoErr();
        FreeVec(aside);
        return __translate_access_io_error_to_errno(error);
    }

    if (__rename_object(old_name, new_name) == DOSFALSE) {
        error = IoErr();
        __rename_object(aside, new_name);
        FreeVec(aside);
        return __translate_access_io_error_to_errno(error);
    }

    if (__delete_object(aside) == DOSFALSE) {
        /* A directory that is not empty cannot be replaced: undo. */
        error = IoErr();
        __rename_object(new_name, old_name);
        __rename_object(aside, new_name);
        FreeVec(aside);
        return __translate_access_io_error_to_errno(error);
    }

    FreeVec(aside);
    return 0;
}
