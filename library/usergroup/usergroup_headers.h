/*
 * $Id: usergroup_headers.h,v 1.8 2006-01-08 12:04:27 clib4devs Exp $
*/

#ifndef _USERGROUP_HEADERS_H
#define _USERGROUP_HEADERS_H

/****************************************************************************/

#ifndef _STDIO_HEADERS_H
#include "stdio_headers.h"
#endif /* _STDIO_HEADERS_H */

/****************************************************************************/

#ifndef _STDLIB_HEADERS_H
#include "stdlib_headers.h"
#endif /* _STDLIB_HEADERS_H */

#ifndef _PWD_H
#include <pwd.h>
#endif /* _PWD_H */

#ifndef _GRP_H
#include <grp.h>
#endif /* _GRP_H */

/* usergroup.library comes with the TCP/IP stack and may not be openable when a
   program is started before the startup-sequence. __ensure_usergroup_library()
   (usergroup/init_exit.c) opens it on demand; every entry point below has to go
   through it before dereferencing __IUserGroup. It leaves errno alone, so the
   caller decides what a missing library means. */
extern BOOL __ensure_usergroup_library(struct _clib4 *__clib4);

/* Bail out of an entry point when usergroup.library is not available. */
#define CHECK_USERGROUP_LIBRARY_R(clib4, error_result) \
	do { \
		if (!__ensure_usergroup_library(clib4)) { \
			SHOWMSG("usergroup.library is not available"); \
			__set_errno_r(clib4, ENOSYS); \
			RETURN(error_result); \
			return (error_result); \
		} \
	} while (0)

#define CHECK_USERGROUP_LIBRARY(error_result) CHECK_USERGROUP_LIBRARY_R(__CLIB4, error_result)

/* Same, for the functions which return nothing. */
#define CHECK_USERGROUP_LIBRARY_VOID() \
	do { \
		if (!__ensure_usergroup_library(__CLIB4)) { \
			SHOWMSG("usergroup.library is not available"); \
			LEAVE(); \
			return; \
		} \
	} while (0)

#define DECLARE_USERGROUPBASE() \
	struct Library   UNUSED	*UserGroupBase  = __CLIB4->__UserGroupBase; \
	struct UserGroupIFace 	*IUserGroup	    = __CLIB4->__IUserGroup

#define DECLARE_USERGROUPBASE_R(clib4) \
	struct Library   UNUSED	*UserGroupBase  = clib4->__UserGroupBase; \
	struct UserGroupIFace 	*IUserGroup	    = clib4->__IUserGroup

#ifndef _PATH_USERS
#define _PATH_USERS  "Devs:Internet/users"
#endif

#include <interfaces/usergroup.h>

/* usergroup.library writes its errno to __clib4->__usergroup_errno, one
   variable for every task of the program (usergroup/init_exit.c). A call
   that may set it goes through __UG_CALL(): it clears the variable and
   makes the call under usergroup_lock, then passes an error on to the
   calling task's errno. errno is left alone when the library sets none. */
extern void __usergroup_call_begin(struct _clib4 *__clib4);
extern LONG __usergroup_call_end(struct _clib4 *__clib4);
extern void __usergroup_call_report(struct _clib4 *__clib4);

#define __UG_CALL(call) \
	({ \
		struct _clib4 *ug_clib4_ = __CLIB4; \
		__typeof__(call) ug_result_; \
		__usergroup_call_begin(ug_clib4_); \
		ug_result_ = (call); \
		__usergroup_call_report(ug_clib4_); \
		ug_result_; \
	})

#define __UG_CALL_VOID(call) \
	do { \
		struct _clib4 *ug_clib4_ = __CLIB4; \
		__usergroup_call_begin(ug_clib4_); \
		(call); \
		__usergroup_call_report(ug_clib4_); \
	} while (0)

/* For getpass(), which waits for the user: usergroup_lock is not held
   while it waits, so other tasks' lookups go on. An error it sets is still
   passed on, unless another task's call cleared it meanwhile. */
extern void __usergroup_call_report_unlocked(struct _clib4 *__clib4);

#define __UG_CALL_UNLOCKED(call) \
	({ \
		struct _clib4 *ug_clib4_ = __CLIB4; \
		__typeof__(call) ug_result_ = (call); \
		__usergroup_call_report_unlocked(ug_clib4_); \
		ug_result_; \
	})

#define __ug_SetupContextTagList(name, tags) __CLIB4->__IUserGroup->ug_SetupContextTagList(name, tags)
#define __ug_GetErr() __CLIB4->__IUserGroup->ug_GetErr()
#define __ug_StrError(err) __CLIB4->__IUserGroup->ug_StrError(err)
#define __getuid() __UG_CALL(__CLIB4->__IUserGroup->getuid())
#define __geteuid() __UG_CALL(__CLIB4->__IUserGroup->geteuid())
#define __setreuid(real, effective) __UG_CALL(__CLIB4->__IUserGroup->setreuid(real, effective))
#define __setuid(uid) __UG_CALL(__CLIB4->__IUserGroup->setuid(uid))
#define __getgid() __UG_CALL(__CLIB4->__IUserGroup->getgid())
#define __getegid() __UG_CALL(__CLIB4->__IUserGroup->getegid())
#define __setregid(real, effective) __UG_CALL(__CLIB4->__IUserGroup->setregid(real, effective))
#define __setgid(gid) __UG_CALL(__CLIB4->__IUserGroup->setgid(gid))
#define __getgroups(gidsetlen, gidset) __UG_CALL(__CLIB4->__IUserGroup->getgroups(gidsetlen, gidset))
#define __setgroups(gidsetlen, gidset) __UG_CALL(__CLIB4->__IUserGroup->setgroups(gidsetlen, gidset))
#define __initgroups(name, basegid) __UG_CALL(__CLIB4->__IUserGroup->initgroups(name, basegid))
#define __getpwnam(login) __UG_CALL(__CLIB4->__IUserGroup->getpwnam(login))
#define __getpwuid(uid) __UG_CALL(__CLIB4->__IUserGroup->getpwuid(uid))

/* getpwnam_r() and getpwuid_r(): look up by name, or by uid when name is NULL. */
extern int __getpw_r(const char *name, uid_t uid, struct passwd *pw, char *buffer, size_t bufsize, struct passwd **result);
#define __setpwent() __UG_CALL_VOID(__CLIB4->__IUserGroup->setpwent())
#define __getpwent() __UG_CALL(__CLIB4->__IUserGroup->getpwent())
#define __endpwent() __UG_CALL_VOID(__CLIB4->__IUserGroup->endpwent())
#define __getgrnam(name) __UG_CALL(__CLIB4->__IUserGroup->getgrnam(name))
#define __getgrgid(gid) __UG_CALL(__CLIB4->__IUserGroup->getgrgid(gid))
#define __setgrent() __UG_CALL_VOID(__CLIB4->__IUserGroup->setgrent())
#define __getgrent() __UG_CALL(__CLIB4->__IUserGroup->getgrent())
#define __endgrent() __UG_CALL_VOID(__CLIB4->__IUserGroup->endgrent())
#define __crypt(key, set) __UG_CALL(__CLIB4->__IUserGroup->crypt(key, set))
#define __ug_GetSalt(user, buf, size) __UG_CALL(__CLIB4->__IUserGroup->ug_GetSalt(user, buf, size))
#define __getpass(prompt) __UG_CALL_UNLOCKED(__CLIB4->__IUserGroup->getpass(prompt))
#define __umask(mask) __UG_CALL(__CLIB4->__IUserGroup->umask(mask))
#define __getumask() __UG_CALL(__CLIB4->__IUserGroup->getumask())
#define __setsid() __UG_CALL(__CLIB4->__IUserGroup->setsid())
#define __getpgrp() __UG_CALL(__CLIB4->__IUserGroup->getpgrp())
#define __getlogin() __UG_CALL(__CLIB4->__IUserGroup->getlogin())
#define __setlogin(name) __UG_CALL(__CLIB4->__IUserGroup->setlogin(name))
#define __setutent() __UG_CALL_VOID(__CLIB4->__IUserGroup->setutent())
#define __getutent() __UG_CALL(__CLIB4->__IUserGroup->getutent())
#define __endutent() __UG_CALL_VOID(__CLIB4->__IUserGroup->endutent())
#define __getlastlog(uid) __CLIB4->__IUserGroup->getlastlog(uid)
#define __setlastlog(uid, name, host) __CLIB4->__IUserGroup->setlastlog(uid, name, host)
#define __getcredentials(task) __CLIB4->__IUserGroup->getcredentials(task)

#endif /* _USERGROUP_HEADERS_H */
