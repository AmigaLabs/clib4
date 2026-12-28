/*
 * $Id: stdio_headers.h,v 2.1 2024-07-20 13:12:59 clib4devs Exp $
*/

#ifndef _STDIO_HEADERS_H
#define _STDIO_HEADERS_H

/*
 * A va_list is tested against NULL only where it is a pointer (PowerPC). On
 * AAPCS it is a structure, which cannot be compared with NULL, and a va_list
 * handed to these routines is always present, so the test is dropped there.
 * On PowerPC the macros expand to exactly the comparison they replace.
 */
#if defined(__arm__) || defined(__aarch64__)
#define VA_LIST_IS_NULL(ap)     (0)
#define VA_ASSERT_NOT_NULL(ap)  ((void)0)
#else
#define VA_LIST_IS_NULL(ap)     ((ap) == NULL)
/* The argument is written without parentheses so assert() stringifies exactly
 * "ap != NULL", as it always did: the PowerPC object is unchanged. */
#define VA_ASSERT_NOT_NULL(ap)  assert(ap != NULL)
#endif

#ifndef EXEC_LIBRARIES_H
#include <exec/libraries.h>
#endif /* EXEC_LIBRARIES_H */

#ifndef EXEC_MEMORY_H
#include <exec/memory.h>
#endif /* EXEC_MEMORY_H */

#ifndef DEVICES_TIMER_H
#include <devices/timer.h>
#endif /* DEVICES_TIMER_H */

#ifndef DOS_DOSEXTENS_H
#include <dos/dosextens.h>
#endif /* DOS_DOSEXTENS_H */

#ifndef DOS_DOSTAGS_H
#include <dos/dostags.h>
#endif /* DOS_DOSTAGS_H */

#ifndef DOS_DOSASL_H
#include <dos/dosasl.h>
#endif /* DOS_DOSASL_H */

#ifndef DOS_RECORD_H
#include <dos/record.h>
#endif /* DOS_RECORD_H */

#ifndef LIBRARIES_LOCALE_H
#include <libraries/locale.h>
#endif /* LIBRARIES_LOCALE_H */

#ifndef UTILITY_HOOKS_H
#include <utility/hooks.h>
#endif /* UTILITY_HOOKS_H */

#ifndef CLIB_ALIB_PROTOS_H
#include <clib/alib_protos.h>
#endif /* CLIB_ALIB_PROTOS_H */

#ifndef PROTO_EXEC_H
#include <proto/exec.h>
#endif /* PROTO_EXEC_H */

#ifndef PROTO_DOS_H
#include <proto/dos.h>
#endif /* PROTO_DOS_H */

#include <features.h>

#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <locale.h>
#include <stdio.h>
#include <errno.h>
#include <ctype.h>

#include <stdio_ext.h>

#include <sys/stat.h>
#include <unistd.h>
#include <dirent.h>
#include <utime.h>
#include <fcntl.h>
#include <dos.h>

#include <math.h>

/****************************************************************************/

#ifndef _STDLIB_HEADERS_H
#include "stdlib_headers.h"
#endif /* _STDLIB_HEADERS_H */

/****************************************************************************/

#ifndef _MATH_FP_SUPPORT_H
#include "math_fp_support.h"
#endif /* _MATH_FP_SUPPORT_H */

#ifndef _MACROS_H
#include "macros.h"
#endif /* _MACROS_H */

#ifndef _DEBUG_H
#include "debug.h"
#endif /* _DEBUG_H */

/****************************************************************************/

#ifndef __CLIB4_IO_H__
#include "clib4_io.h"
#endif /* __CLIB4_IO_H__ */

#ifndef _STDIO_INTERNAL_H
#include "stdio_internal.h"
#endif /* _STDIO_INTERNAL_H */

/****************************************************************************/

/* Forward declarations for below... */
struct fd;
struct iob;

/****************************************************************************/

/* The directory entry type a socket is identified with (in a FileInfoBlock). */
#define ST_SOCKET (31082002)

/* The same for a console stream. */
#define ST_CONSOLE (20050402)

/* And something for NIL: */
#define ST_NIL (20060920)

/* The protection bits that go with ST_CONSOLE and ST_NIL: read and write
   for everyone, no execute. */
#define DEVICE_PROTECTION (EXDF_NO_EXECUTE | EXDF_GRP_READ | EXDF_GRP_WRITE | EXDF_GRP_DELETE | \
                           EXDF_OTR_READ | EXDF_OTR_WRITE | EXDF_OTR_DELETE)

/* The protection bits stat() reports for a pipe (mode 0600) and for a
   socket (mode 0777). */
#define PIPE_PROTECTION (EXDF_NO_EXECUTE)
#define SOCKET_PROTECTION (EXDF_GRP_READ | EXDF_GRP_WRITE | EXDF_GRP_DELETE | EXDF_GRP_EXECUTE | \
                           EXDF_OTR_READ | EXDF_OTR_WRITE | EXDF_OTR_DELETE | EXDF_OTR_EXECUTE)

/* File is an unix socket. */
#define ST_USOCKET (140420236)


/****************************************************************************/

/* The file action function for buffered files. */
typedef int64_t (*file_action_iob_t)(struct _clib4 *__clib4, struct iob * iob, struct file_action_message * fam);

#define UNGET 8

/****************************************************************************/

/* The three file buffering modes supported. */
#define IOBF_BUFFER_MODE_FULL	_IOFBF	/* Buffer is flushed when it fills up */
#define IOBF_BUFFER_MODE_LINE	_IOLBF	/* Buffer is flushed when it fills up
										   or when a line end character is sent
										   to it */
#define IOBF_BUFFER_MODE_NONE	_IONBF	/* The buffer is never used */

/****************************************************************************/

/* CAREFUL: these mask/flag definitions must match the public definitions
            in <stdio.h> or there will be trouble! */

#define IOBF_BUFFER_MODE	3		/* This is actually a mask which covers
									   the first two bits, both of which
									   contain the buffering mode to use. */
#define IOBF_EOF_REACHED	(1<<2)	/* If this flag is set, then the end of
									   the file was reached while reading
									   from it. */
#define IOBF_READ			(1<<3)	/* If this flag is set then data can
									   be read from this file. */
#define IOBF_WRITE			(1<<4)	/* If this flag is set then data can be
									   written to this file. */
#define IOBF_IN_USE			(1<<5)	/* If this flag is set then this file
									   is not available for allocation */
#define IOBF_ERROR			(1<<6)	/* An error was generated by an I/O
									   operation. */
#define IOBF_TEMP			(1<<7)	/* If this flag is set then the file will
									   be deleted after it has been closed */
#define IOBF_NO_NUL			(1<<8)	/* Don't NUL-terminate strings written to
									   this stream. */
#define IOBF_INTERNAL		(1<<9)	/* Not a regular file, but a buffered
									   file handle made up on the spot in
									   vsprintf(), etc. */
#define IOBF_LOCKED 		(1<<10)	/* File is locked by ObtainSemaphore */
#define IOBF_NO_CLOSE 		(1<<11)	/* Don't close this file */

#define IOBF_LITTLE_ENDIAN	(1<<12) /* Return values in Little Endian mode */
/****************************************************************************/

/* Each file handle is represented by the following structure. Note that this
   must match the layout of the public 'FILE' structure in <stdio.h> or
   things will take a turn for the worse! */
typedef struct iob {
    /************************************************************************/
    /* Public portion — must match struct __sFILE in <stdio.h> exactly!     */
    /************************************************************************/

    unsigned long		iob_Flags;				/* Properties and options associated with this file */
    unsigned char *		iob_Buffer;				/* Points to the file buffer */
    off_t				iob_BufferSize;			/* Size of the buffer in bytes */
    off_t				iob_BufferPosition;		/* Current read position in the buffer */
    off_t				iob_BufferReadBytes;	/* Number of bytes available for reading */
    off_t				iob_BufferWriteBytes;	/* Number of bytes written but not yet flushed */

    _mbstate_t 			iob_mbState;			/* for wide char stdio functions. */
	int   				iob_Flags2;				/* for future use */

    /* Function pointers — previously pad[5], now activated for I/O dispatch.
     * These map to the _read/_write/_seek/_close/_seek64 fields in __sFILE. */
    ssize_t (*_read)(void *cookie, char *buf, int n);
    ssize_t (*_write)(void *cookie, const char *buf, int n);
    fpos_t (*_seek)(void *cookie, fpos_t offset, int whence);
    int (*_close)(void *cookie);
    fpos_t (*_seek64)(void *cookie, fpos_t offset, int whence);

    /************************************************************************/
	/* Public portion ends here                                             */
	/************************************************************************/

    /* --- Existing private fields (kept for transition) --- */
    file_action_iob_t	iob_Action;				/* TRANSITION: legacy I/O dispatch, will be removed */
    int					iob_SlotNumber;			/* TRANSITION: iob table index, will be removed */
    int					iob_Descriptor;			/* Associated file descriptor number */
    STRPTR				iob_String;				/* TRANSITION: string I/O source pointer */
    int64_t				iob_StringSize;			/* TRANSITION: string buffer capacity */
    int64_t				iob_StringPosition;		/* TRANSITION: string read/write position */
    int64_t				iob_StringLength;		/* TRANSITION: string data length */
    char *				iob_File;				/* TRANSITION: debug source file tracking */
    int					iob_Line;				/* TRANSITION: debug source line tracking */
    APTR				iob_CustomBuffer;		/* A custom buffer allocated by setvbuf() */
    char *				iob_TempFileName;		/* If this is a temporary file, this is its name */
    BPTR				iob_TempFileLock;		/* The directory in which this temporary file is stored */
    UBYTE				iob_SingleByte;			/* Fall-back buffer for 'unbuffered' files */
    struct SignalSemaphore *iob_Lock;		    /* For thread locking */
    struct Task *       iob_TaskLock;           /* Task who owns lock */
	BOOL				iob_isVBuffer;			/* TRUE if iob_CustomBuffer is set from setvbuf */

    /* --- New fields for newlib-style buffer management --- */
    void *				_cookie;				/* Cookie passed to function pointers (usually this iob) */
    struct __sbuf		_ub;					/* Ungetc pushback buffer */
    unsigned char		_ubuf[3];				/* Small inline ungetc buffer */
    unsigned char		_nbuf[1];				/* Single-byte fallback for unbuffered streams */
    struct __sbuf		_lb;					/* Line buffer scratch (for fgetline) */
    int					_blksize;				/* Block size hint from stat */
    fpos_t				_offset;				/* Cached seek offset (valid when IOBF_OFF set) */
} __iob64;

/****************************************************************************/
/*
 * Per-process stdin/stdout/stderr access.
 *
 * __sf[3] and __sglue are now per-process fields in struct _clib4,
 * allocated by stdio_file_init and freed by __close_all_files.
 * There are no shared globals for these any more.
 */

/****************************************************************************/

#define __getc(c4,f) \
	((((struct iob *)(f))->iob_BufferPosition < ((struct iob *)(f))->iob_BufferReadBytes) ? \
	  ((struct iob *)(f))->iob_Buffer[((struct iob *)(f))->iob_BufferPosition++] : \
	  __fgetc(c4,(FILE *)(f)))

#define __ungetc(c4,f) \
	((((struct iob *)(f))->iob_BufferPosition >= 0 ? \
	  ((struct iob *)(f))->iob_Buffer[(--(struct iob *)(f))->iob_BufferPosition] : \
	  __fgetc(c4,(FILE *)(f)))

/* Caution: this putc() variant will evaluate the 'c' parameter more than once. */
#define __putc(c4,c,f,m) \
	(((((struct iob *)(f))->iob_BufferWriteBytes < ((struct iob *)(f))->iob_BufferSize)) ? \
	  (((struct iob *)(f))->iob_Buffer[((struct iob *)(f))->iob_BufferWriteBytes++] = (c), \
	  (((m) == IOBF_BUFFER_MODE_LINE && (c) == '\n') ? \
	   __flush_r(c4, f) : \
	   ((c) & 255))) : \
	  __fputc(c4,(c),(f),(m)))

#define __putc_fully_buffered(c4,c,f) \
	(((((struct iob *)(f))->iob_BufferWriteBytes < ((struct iob *)(f))->iob_BufferSize)) ? \
	  (((struct iob *)(f))->iob_Buffer[((struct iob *)(f))->iob_BufferWriteBytes++] = (c)) : \
	  __fputc(c4,(c),(f),IOBF_BUFFER_MODE_FULL))

/* Caution: this putc() variant will evaluate the 'c' parameter more than once. */
#define __putc_line_buffered(c4,c,f) \
	(((((struct iob *)(f))->iob_BufferWriteBytes < ((struct iob *)(f))->iob_BufferSize)) ? \
	  (((struct iob *)(f))->iob_Buffer[((struct iob *)(f))->iob_BufferWriteBytes++] = (c), \
	  (((c) == '\n') ? \
	   __flush_r(c4, f) : \
	   ((c) & 255))) : \
	  __fputc(c4,(c),(f),IOBF_BUFFER_MODE_LINE))

/****************************************************************************/

/* The file action function for unbuffered files. */
typedef int64_t (*file_action_fd_t)(struct _clib4 *__clib4, struct fd * fd,struct file_action_message * fam);

/****************************************************************************/

/* Function to be called before a file descriptor is "closed". */
typedef void (*fd_cleanup_t)(struct _clib4 *__clib4, struct fd * fd);

/****************************************************************************/

/* How many child processes per pipe read end are remembered as writers */
#define PIPE_WRITER_SLOTS 4

/* What a pipe() holds: one PIPE: buffer of this size. A buffer count of 0 in
 * the PIPE: name would mean "no limit": writes never block and never fail,
 * and a writer that fills the pipe until it is full uses up all memory. */
#define PIPE_CAPACITY 65536

struct fd {
	int							fd_Version;			/* Version number of this definition
													   of the 'fd' data structure. */
	file_action_fd_t			fd_Action;			/* Function to invoke to perform actions */
	void *						fd_UserData;		/* To be used by custom file action
													   functions */
	ULONG						fd_Flags;			/* File properties */

	union
	{
		BPTR					fdu_File;			/* A dos.library file handle */
		LONG					fdu_Socket;			/* A socket identifier */
	} fdu_Default;

	/************************************************************************/
	/* Public portion ends here                                             */
	/************************************************************************/

	APTR						fd_Lock;			/* For thread locking */
    signed long long		    fd_Position;		/* Cached file position (seek offset). */
	fd_cleanup_t				fd_Cleanup;			/* Cleanup function, if any. */

	struct fd *					fd_Original;		/* NULL if this is not a dup()ed file
													   descriptor; points to original
													   descriptor if non-NULL */
	struct fd *					fd_NextAlias;		/* Points to next duplicate of this
													   file descriptor; NULL for none */
	void *						fd_Aux;				/* Auxilliary data for "special" files,
													   e.g. termios support. */
	struct FileLockNode *		fd_LockNode;		/* Record locking: this file's node in
													   the global lock list, as found when
													   the lock was set; only a hint */
	uint32						fd_PipeId;			/* Both ends of a pipe() share this
													   non-zero id; 0 for anything else */
	uint32						fd_PipeWriterPids[PIPE_WRITER_SLOTS];	/* Pipe read end: children that were
													   given the write end; lets select()
													   and poll() see end-of-file */
};

/****************************************************************************/

/* Files and directories to be unlinked when the program exits. */
struct UnlinkNode {
	struct MinNode	uln_MinNode;

	BPTR			uln_Lock;		/* Lock on the directory to which the
									   name is relative */
	STRPTR			uln_Name;		/* The name of the file to remove */
};

struct bcpl_name {
	unsigned char name[256];
};

/****************************************************************************/

/*extern int __iob_write_buffer_is_full(struct iob * file);*/

#define __iob_write_buffer_is_full(file) \
	(((struct iob *)file)->iob_BufferSize > 0 && \
	((struct iob *)file)->iob_BufferWriteBytes == ((struct iob *)file)->iob_BufferSize)

/****************************************************************************/

#define __iob_write_buffer_is_valid(file) \
	(((struct iob *)file)->iob_BufferWriteBytes > 0)

/****************************************************************************/

#define __iob_num_unwritten_bytes(file) \
	(((struct iob *)file)->iob_BufferWriteBytes)

/****************************************************************************/



/****************************************************************************/

#define __fd_is_aliased(fd) \
	((fd)->fd_Original != NULL || (fd)->fd_NextAlias != NULL)

/****************************************************************************/

extern void	__stdio_lock(struct _clib4 *__clib4);
extern void	__stdio_unlock(struct _clib4 *__clib4);
extern void	__stdio_lock_exit(struct _clib4 *__clib4);
extern int	__stdio_lock_init(struct _clib4 *__clib4);

extern void __fd_lock(struct fd *fd);
extern void __fd_attemptLock(struct fd *fd);
extern void __fd_unlock(struct fd *fd);

extern BPTR __resolve_fd_file(struct fd * fd);

extern void __funlockfile_r(struct _clib4 *__clib4, FILE *stream);
extern void __flockfile_r(struct _clib4 *__clib4, FILE *stream);
extern int __ftrylockfile_r(struct _clib4 *__clib4, FILE *stream);
extern int __ungetc_r(struct _clib4 *__clib4, int c, FILE *stream);
int __ferror_r(struct _clib4 *__clib4, FILE *stream, BOOL lock);
extern int __fflush_r(struct _clib4 *__clib4, FILE *stream);
extern void __clearerr_r(struct _clib4 *__clib4, FILE *stream);
extern int __vfprintf_r(struct _clib4 *__clib4, FILE *f, const char *format, va_list ap);
extern int __fputs_r(struct _clib4 *__clib4, const char *s, FILE *stream);
extern int __fputc_r(struct _clib4 *__clib4, int c, FILE *stream);
extern size_t __fread_internal(void *ptr, size_t element_size, size_t count, FILE *stream);

/* Wake the threads waiting in select()/poll() for input on this pipe()
 * (fd_PipeId), after a write to it or the close of a write end. */
extern void __pipe_ring(struct _clib4 *__clib4, uint32 pipe_id);

#define __stdin_r(x)  (FILE *)((x)->__sf[0])
#define __stdout_r(x) (FILE *)((x)->__sf[1])
#define __stderr_r(x) (FILE *)((x)->__sf[2])

extern int __fputc_r(struct _clib4 *__clib4, int c, FILE *stream);

#define console_prefix "CON:20/20/600/150/"
#define console_suffix " Output/AUTO/CLOSE/WAIT"

//#define DEBUG_LOCKS
#ifdef DEBUG_LOCKS
void __stdio_lock_special(char const *caller_name, struct _clib4 *__clib4);
void __stdio_lock_real(struct _clib4 *__clib4);
void __stdio_unlock_special(char const *caller_name, struct _clib4 *__clib4);
void __stdio_unlock_real(struct _clib4 *__clib4);
#define __stdio_lock(x) __stdio_lock_special(__func__, x)
#define __stdio_unlock(x) __stdio_unlock_special(__func__, x)
#endif

#ifndef _STDIO_PROTOS_H
#include "stdio_protos.h"
#endif /* _STDIO_PROTOS_H */

#endif /* _STDIO_HEADERS_H */
