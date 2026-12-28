/*
 * $Id: stat_convertfileinfo.c,v 1.9 2006-09-20 19:46:57 clib4devs Exp $
*/

#ifndef _STAT_HEADERS_H
#include "stat_headers.h"
#endif /* _STAT_HEADERS_H */

#ifndef _LOCALE_HEADERS_H
#include "locale_headers.h"
#endif /* _LOCALE_HEADERS_H */

#ifndef _TIME_HEADERS_H
#include "time_headers.h"
#endif /* _TIME_HEADERS_H */

#include <strings.h>

// #define FILE_INFO_DEBUG if you want to track file info conversion

// define FILE_INFO_DEBUG
#if defined(FILE_INFO_DEBUG) && !defined(DEBUG)
#error "FILE_INFO_DEBUG NEEDS DEBUG FLAG ON"
#endif

void __convert_file_info_to_stat(
	const struct MsgPort *file_system,
	const struct ExamineData *fib,
	struct stat *st) // TODO - Change to stat64
{
	time_t mtime;
	mode_t mode;
	ULONG flags;

#ifdef FILE_INFO_DEBUG	
	ENTER();

	assert(fib != NULL && st != NULL);

	SHOWVALUE(fib->ObjectID);
	SHOWVALUE(fib->Type);
	SHOWSTRING(fib->Name);
	SHOWVALUE(fib->Protection);
	SHOWVALUE(fib->FileSize);
	SHOWVALUE(fib->Date.ds_Days);
	SHOWVALUE(fib->Date.ds_Minute);
	SHOWVALUE(fib->Date.ds_Tick);
	SHOWSTRING(fib->Comment);
	SHOWVALUE(fib->OwnerUID);
	SHOWVALUE(fib->OwnerGID);
#endif

	memset(st, 0, sizeof(*st));

	flags = fib->Protection;

	/* NIL: and console streams: the null device and terminals are
	   character special files. Their examine data is made up and has no
	   protection bits of its own; they can be read and written by
	   everyone. */
	if (fib->Type == ST_NIL || fib->Type == ST_CONSOLE) {
		mode = S_IFCHR;
		flags = DEVICE_PROTECTION;
	} else if (EXD_IS_PIPE(fib)) {
		/* The PIPE: handler gives each end of a pipe made-up protection
		   bits (the write end none, the read end read only). A pipe can
		   be read and written by its owner, as elsewhere. */
		mode = S_IFIFO;
		flags = PIPE_PROTECTION;
	} else if (fib->Type == ST_SOCKET || EXD_IS_SOCKET(fib)) {
		/* clib4's socket hook reports its own type, ST_SOCKET, which
		   EXD_IS_SOCKET() does not know. A socket has no protection of its
		   own; everyone may use it, as elsewhere. */
		mode = S_IFSOCK;
		flags = SOCKET_PROTECTION;
	} else if (EXD_IS_FILE(fib))
		mode = S_IFREG;
	else if (EXD_IS_DIRECTORY(fib))
		mode = S_IFDIR;
	else if (EXD_IS_SOFTLINK(fib))
		mode = S_IFLNK;
	else
		mode = S_IFREG;

	if (FLAG_IS_CLEAR(flags, EXDF_NO_READ))
		SET_FLAG(mode, S_IRUSR);

	if (FLAG_IS_CLEAR(flags, EXDF_NO_WRITE) && FLAG_IS_CLEAR(flags, EXDF_NO_DELETE))
		SET_FLAG(mode, S_IWUSR);

	if (FLAG_IS_CLEAR(flags, EXDF_NO_EXECUTE))
		SET_FLAG(mode, S_IXUSR);

	if (FLAG_IS_SET(flags, EXDF_GRP_READ))
		SET_FLAG(mode, S_IRGRP);

	if (FLAG_IS_SET(flags, EXDF_GRP_WRITE) && FLAG_IS_SET(flags, EXDF_GRP_DELETE))
		SET_FLAG(mode, S_IWGRP);

	if (FLAG_IS_SET(flags, EXDF_GRP_EXECUTE))
		SET_FLAG(mode, S_IXGRP);

	if (FLAG_IS_SET(flags, EXDF_OTR_READ))
		SET_FLAG(mode, S_IROTH);

	if (FLAG_IS_SET(flags, EXDF_OTR_WRITE) && FLAG_IS_SET(flags, EXDF_OTR_DELETE))
		SET_FLAG(mode, S_IWOTH);

	if (FLAG_IS_SET(flags, EXDF_OTR_EXECUTE))
		SET_FLAG(mode, S_IXOTH);

	mtime = __convert_datestamp_to_time(&fib->Date);

	if (!EXD_IS_DIRECTORY(fib))
	{
		st->st_nlink = 1;
		st->st_size = fib->FileSize;
	}
	else
	{
		st->st_nlink = 2;
	}

	st->st_ino = fib->ObjectID;
	st->st_dev = (dev_t)file_system;
	st->st_mode = mode;
	st->st_mtime = mtime;
	st->st_atime = mtime;
	st->st_ctime = mtime;
	st->st_uid = fib->OwnerUID;
	st->st_gid = fib->OwnerGID;
	st->st_blksize = 512;
	st->st_blocks = (st->st_size + st->st_blksize - 1) / st->st_blksize;

#ifdef FILE_INFO_DEBUG	
	SHOWVALUE(st->st_nlink);
	SHOWVALUE(st->st_size);
	SHOWVALUE(st->st_ino);
	SHOWVALUE(st->st_dev);
	SHOWVALUE(st->st_mode);
	SHOWVALUE(st->st_mtime);
	SHOWVALUE(st->st_atime);
	SHOWVALUE(st->st_ctime);
	SHOWVALUE(st->st_uid);
	SHOWVALUE(st->st_gid);
	SHOWVALUE(st->st_blksize);
	SHOWVALUE(st->st_blocks);
	LEAVE();
#endif
}

#define INO_HASH_START 2166136261UL

/* FNV-1a over the name, letters folded: the volume's names are not case sensitive. */
static uint32 hash_name(uint32 hash, const char *name)
{
	const unsigned char *p;

	for (p = (const unsigned char *)name; *p != '\0'; p++) {
		hash ^= (uint32)((*p >= 'A' && *p <= 'Z') ? *p + 32 : *p);
		hash *= 16777619UL;
	}
	return hash;
}

/*
 * The number of a soft link itself: a hash of its full name, as below for an
 * object whose filesystem gives none. EX_RawStringNameInput and ExamineDir()
 * do report a number for a link, but SFS gives the address of a buffer, which
 * it uses for other links later.
 */
ino_t __soft_link_ino(const char *name)
{
	/* With the slashes: "sub//link" is in the directory that sub is in */
	const char *link_name = (const char *)FilePart((STRPTR)name);
	size_t length = (size_t)(link_name - name);
	char dir_name[1024];
	ino_t ino = 0;
	BPTR dir_lock;

	if (length >= sizeof(dir_name))
		return 0;
	memcpy(dir_name, name, length);
	dir_name[length] = '\0';

	dir_lock = Lock(dir_name, SHARED_LOCK);
	if (dir_lock != BZERO) {
		if (NameFromLock(dir_lock, dir_name, sizeof(dir_name))) {
			uint32 hash = hash_name(INO_HASH_START, dir_name);

			length = strlen(dir_name);
			/* No '/' after the ':' of a volume */
			if (length > 0 && dir_name[length - 1] != ':')
				hash = hash_name(hash, "/");
			ino = (ino_t)hash_name(hash, link_name);
		}
		UnLock(dir_lock);
	}
	return ino;
}

/*
 * An identity for a file whose filesystem gives none.
 *
 * A handler that reports no object identifier leaves st_ino at zero for
 * every file on the volume. Code that tells files apart by (st_dev,
 * st_ino) then takes them all for one file: SQLite shares one lock and
 * shared-memory record between every database in a directory, keeps
 * descriptors open that it believes another connection still needs, and
 * a later Delete() of the database fails with "object in use". The full
 * path names the file on its volume, so a hash of it stands in.
 */
void __stat_fallback_ino(struct stat *st, BPTR lock, BPTR file)
{
	char name[1024];
	uint32 h;
	BOOL ok;

	if (st->st_ino != 0)
		return;

	if (lock != BZERO)
		ok = NameFromLock(lock, name, sizeof(name));
	else if (file != BZERO)
		ok = NameFromFH(file, name, sizeof(name));
	else
		ok = FALSE;
	if (!ok)
		return;

	h = hash_name(INO_HASH_START, name);
	st->st_ino = (h != 0) ? (ino_t)h : 1;
}

/*
 * Examine data for a name that cannot be locked although it names a
 * device.
 *
 * NIL: is handled by dos.library itself and is not in the device list,
 * so Lock() fails with ERROR_OBJECT_NOT_FOUND although the name can be
 * opened. A handler that is not a file system, such as CON: or RAW:,
 * rejects Lock() with ERROR_ACTION_NOT_KNOWN. Both name a character
 * device, which is described as fstat() describes a stream opened on it.
 * PIPE: rejects Lock() the same way, but a pipe is not a character
 * device and a pipe name does not exist before it is opened, so it is
 * not taken. Returns FALSE if the name is no such device.
 */
BOOL __examine_device_name(const char *name, LONG lock_error, struct ExamineData *exd)
{
	memset(exd, 0, sizeof(*exd));

	if (strcasecmp(name, "NIL:") == SAME)
		exd->Type = ST_NIL;
	else if (lock_error == ERROR_ACTION_NOT_KNOWN && strncasecmp(name, "PIPE:", 5) != SAME)
		exd->Type = ST_CONSOLE;
	else
		return FALSE;

	exd->Protection = DEVICE_PROTECTION;
	DateStamp(&exd->Date);

	return TRUE;
}
