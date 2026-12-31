/*
 * $Id: usergroup_init_exit.c,v 1.12 2006-01-08 12:04:27 clib4devs Exp $
*/

#ifndef _USERGROUP_HEADERS_H
#include "usergroup_headers.h"
#endif /* _USERGROUP_HEADERS_H */

#ifndef _STDLIB_CONSTRUCTOR_H
#include "stdlib_constructor.h"
#endif /* _STDLIB_CONSTRUCTOR_H */

#include "group_list.h"

/****************************************************************************/

/* Pointer to errno, length == sizeof(long) */
#define UGT_ERRNOLPTR 0x80000004

/****************************************************************************/

void usergroup_exit(void) {
	ENTER();
    struct _clib4 *__clib4 = __CLIB4;

	__forget_group_list(__clib4);

	if (__clib4->__IUserGroup != NULL) {
		DropInterface((struct Interface *)__clib4->__IUserGroup);
        __clib4->__IUserGroup = NULL;
	}

	if (__clib4->__UserGroupBase != NULL) {
		CloseLibrary(__clib4->__UserGroupBase);
        __clib4->__UserGroupBase = NULL;
	}

	LEAVE();
}

/****************************************************************************/

/* Open usergroup.library and set up this process's context. Returns TRUE when
 * __UserGroupBase/__IUserGroup are usable afterwards.
 *
 * Callers must serialise concurrent invocations; usergroup_init() runs before
 * the process has any other thread and __ensure_usergroup_library() takes
 * usergroup_lock.
 */
static BOOL
open_usergroup_library(struct _clib4 *__clib4) {
	struct TagItem tags[2];
	BOOL success = FALSE;

	ENTER();

	if (__clib4->__IUserGroup != NULL) {
		/* Somebody opened it already. */
		success = TRUE;
		goto out;
	}

    __clib4->__UserGroupBase = OpenLibrary("usergroup.library", 0);

	if (__clib4->__UserGroupBase != NULL) {
        __clib4->__IUserGroup = (struct UserGroupIFace *)GetInterface(__clib4->__UserGroupBase, "main", 1, 0);
		if (__clib4->__IUserGroup == NULL) {
			CloseLibrary(__clib4->__UserGroupBase);
            __clib4->__UserGroupBase = NULL;
		}
	}

	if (__clib4->__UserGroupBase == NULL) {
		SHOWMSG("usergroup.library did not open");
		goto out;
	}

	/* The library writes its errno to one address for every task of the
	   program. It is not any task's errno: the calls pass an error on to
	   the calling task (usergroup_headers.h). */
	tags[0].ti_Tag = UGT_ERRNOLPTR;
	tags[0].ti_Data = (ULONG)&__clib4->__usergroup_errno;

	tags[1].ti_Tag = TAG_END;

	if (__ug_SetupContextTagList(__clib4->__progname, tags) != 0)
	{
		SHOWMSG("could not initialize usergroup.library");

		DropInterface((struct Interface *)__clib4->__IUserGroup);
		__clib4->__IUserGroup = NULL;
		CloseLibrary(__clib4->__UserGroupBase);
		__clib4->__UserGroupBase = NULL;
		goto out;
	}

	success = TRUE;

out:

	SHOWVALUE(success);
	RETURN(success);
	return success;
}

/****************************************************************************/

/* Make sure usergroup.library is available before one of its functions is used.
 *
 * usergroup.library ships with the TCP/IP stack and, depending on the version,
 * needs bsdsocket.library itself: a program which runs before the
 * startup-sequence may well be unable to open it. clib4 used to open it in its
 * constructor and killed the whole process when that failed, so a program that
 * never looks at a user or a group could not even start that early.
 *
 * Like __ensure_socket_library(), this opens the library on demand and retries
 * on every call, so a program started before the stack came up still gets the
 * real user/group database as soon as the library shows up.
 *
 * Returns TRUE when usergroup.library can be used, FALSE otherwise. errno is
 * left alone: the callers decide what a missing library means for them.
 */
BOOL
__ensure_usergroup_library(struct _clib4 *__clib4) {
	BOOL result;

	if (__clib4 == NULL) {
		return FALSE;
	}

	/* Fast path: already open. */
	if (__clib4->__IUserGroup != NULL) {
		return TRUE;
	}

	if (__clib4->usergroup_lock != NULL)
		ObtainSemaphore(__clib4->usergroup_lock);

	result = open_usergroup_library(__clib4);

	if (__clib4->usergroup_lock != NULL)
		ReleaseSemaphore(__clib4->usergroup_lock);

	return result;
}

/****************************************************************************/

/* Before a usergroup.library call that may set errno: take usergroup_lock
 * (a SignalSemaphore, so a task may nest calls) and clear the library's
 * errno variable. */
void
__usergroup_call_begin(struct _clib4 *__clib4) {
	if (__clib4->usergroup_lock != NULL)
		ObtainSemaphore(__clib4->usergroup_lock);

	__clib4->__usergroup_errno = 0;
}

/* After the call: read the library's errno variable, clear it again and
 * release usergroup_lock. Returns the error, 0 if there is none. */
LONG
__usergroup_call_end(struct _clib4 *__clib4) {
	LONG error = __clib4->__usergroup_errno;

	__clib4->__usergroup_errno = 0;

	if (__clib4->usergroup_lock != NULL)
		ReleaseSemaphore(__clib4->usergroup_lock);

	return error;
}

/* __usergroup_call_end(), then pass an error on to the calling task's
 * errno, as the library did when it wrote errno itself. */
void
__usergroup_call_report(struct _clib4 *__clib4) {
	LONG error = __usergroup_call_end(__clib4);

	if (error != 0)
		__set_errno(error);
}

/* After a call made without usergroup_lock (getpass()). */
void
__usergroup_call_report_unlocked(struct _clib4 *__clib4) {
	LONG error = __clib4->__usergroup_errno;

	if (error != 0) {
		__clib4->__usergroup_errno = 0;
		__set_errno(error);
	}
}

void usergroup_init(void) {
    struct _clib4 *__clib4 = __CLIB4;

	ENTER();

	/* One left by a program that never ended properly, at the same address */
	__forget_group_list(__clib4);

	/* Not being able to open usergroup.library is not a fatal condition:
	 * see __ensure_usergroup_library() above. */
	(void) open_usergroup_library(__clib4);

	LEAVE();

	CONSTRUCTOR_SUCCEED();
}
