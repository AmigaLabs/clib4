/*
 * $Id: dirent_headers.h,v 1.9 2006-01-08 12:04:22 clib4devs Exp $
*/

#ifndef _DIRENT_HEADERS_H
#define _DIRENT_HEADERS_H

/****************************************************************************/

#ifndef _STDIO_HEADERS_H
#include "stdio_headers.h"
#endif /* _STDIO_HEADERS_H */

/****************************************************************************/

#ifndef _STDLIB_HEADERS_H
#include "stdlib_headers.h"
#endif /* _STDLIB_HEADERS_H */

#ifndef _MACROS_H
#include "macros.h"
#endif /* _MACROS_H */

/****************************************************************************/

struct DirectoryHandle
{
	struct MinNode			dh_MinNode;
	BPTR					dh_DirLock;
	struct ExamineData *	dh_FileInfo;
	APTR 					dh_Context; 
	struct dirent			dh_DirectoryEntry;

	int						dh_Position;
	struct Node *			dh_VolumeNode;
	struct MinList			dh_VolumeList;
	BOOL					dh_ScanVolumeList;
    int                     dh_Fd;              // For fdopendir()
	ino_t					dh_ObjectID;
#ifdef ARIAOS4
	int						dh_InLedger;		// How many of its objects the kernel's ledger holds
#endif
};

extern void __dirent_lock(struct _clib4 *__clib4);
extern void __dirent_unlock(struct _clib4 *__clib4);

#endif /* _DIRENT_HEADERS_H */
