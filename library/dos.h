/*
 * $Id: dos.h,v 2.0 2023-05-17 09:40:06 clib4devs Exp $
*/

#ifndef _DOS_H
#define _DOS_H

#include "include/features.h"

#include "include/stdio.h"
#include "include/stddef.h"
#include "include/signal.h"
#include "include/sys/resource.h"
#include "include/sys/syslimits.h"
#include "include/wchar.h"
#include "include/setjmp.h"
#include "include/time.h"
#include "include/resolv.h"
#include "include/locale.h"

#include "wmem_allocator.h"

#include <exec/types.h>
#include <exec/lists.h>
#include <exec/semaphores.h>
/* struct StackSwapStruct is a member of struct _clib4 below; its definition is
 * in exec/tasks.h, which the PowerPC SDK's own includes happened to pull in. */
#include <exec/tasks.h>

/* The CPU time of one task of a program, counted by exec's tc_Launch and
 * tc_Switch hooks (see time/cpu_clock.c): time base ticks in the slices it
 * ran, up to its last switch. Only the task's own hooks write it; switches
 * changes with each slice, so that a reader can tell that it was switched
 * out while it read. */
struct __cpu_clock {
    volatile uint64 launched;      /* The time base when the task last got the CPU */
    volatile uint64 total;         /* Ticks counted so far */
    volatile uint32 switches;      /* Changes at each switch */
    volatile BOOL counting;        /* The hooks are set */
};

/* Node structure for timer list. One per thread that armed an ITIMER_REAL
 * timer (setitimer(), alarm()); the list is __clib4->tmr_real_list, guarded
 * by __clib4->__itimer_semaphore. The node, its reply port and the timer
 * process belong to the owner thread, which created them and is the only one
 * that sends commands and removes the node; the timer process stays alive,
 * disarmed, until the owner removes the node (see itimer_tasks.c). */
struct TimerNode {
    struct MinNode tn_Node;
    struct Process *tn_Process;    /* The timer process */
    uint32 tn_ThreadID;            /* The thread ID that created this timer */
    /* Only clib4.library itself uses what follows: libpthread.a of older
       releases knows the three fields above, and stops a timer process
       with SIGBREAKF_CTRL_F, which this one still honours. */
    struct MsgPort *tn_Port;       /* The timer process's command port, NULL once it has gone */
    struct MsgPort *tn_ReplyPort;  /* The owner's port for the replies */
    struct Task *tn_Owner;         /* The owner thread, woken when SIGALRM is raised */
    struct itimerval tn_Value;     /* it_interval as armed; it_value unused */
    struct timeval tn_Expire;      /* Uptime of the next expiry, 0 0 while disarmed */
    BOOL tn_Changed;               /* tn_New was set by a handler on the timer process */
    struct itimerval tn_New;
    uint32 tn_ProcessID;           /* Of tn_Process, to wait for its end */
    void *tn_Startup;              /* The owner's start message, while it starts */
    void *tn_ExitJmp;              /* A jmp_buf of the timer process while a handler runs there:
                                      exit() in the handler goes back to it (itimer_tasks.c) */
};

/* Category name handling variables.  */
#define NUM_LOCALES                (LC_MAX + 1)
#define MAX_LOCALE_NAME_LEN        256
/* "C" or "C-<codeset>": the LC_CTYPE encoding the wide character functions use */
#define LOCALE_ENCODING_LEN        (ENCODING_LEN + 3)
/* setlocale(LC_ALL, NULL) of a mixed locale: "LC_<category>=<name>" per category */
#define LOCALE_ALL_NAME_LEN        1024
/* arc4Random stuff */
#define RANDOMDEV               "RANDOM:"
#define KEYSIZE                    128

__BEGIN_DECLS

typedef struct _wof_allocator_t wof_allocator_t;
typedef void (*signal_handler_t)(int sig);
typedef int32 BPTR;
typedef short BOOL;

struct ExitTrapNode {
    struct MinNode etn_MinNode;

    void (*etn_Function)(void);
};

struct mofile_s {
    struct mofile_s *next;
    char path[PATH_MAX];
    const char *plural_rule;
    unsigned long nplurals;
    void *map;
    size_t size;
};

struct arc4_stream {
    uint8_t i;
    uint8_t j;
    uint8_t s[256];
};

/*
 * Obtain the low level 'file' handle or socket ID bound to a file
 * descriptor. This function returns 0 for success and non-zero
 * otherwise (if, for example, the file descriptor value you
 * provided is not valid; errno will be set to the appropriate
 * error code, too). Put a pointer to the file handle variable you
 * want to be filled in into the second parameter to this function.
 */
extern int __get_default_file(int file_descriptor, long *file_ptr);

/*
 * If this function pointer is not NULL, it must point to a function which
 * figures out how much stack space is required to run the program. The
 * function return value replaces the value of the __stack_size variable
 * if it is not equal to zero.
 *
 * At the time this function is invoked, dos.library and utility.library
 * have already been opened for you.
 */
extern unsigned int (*__get_default_stack_size)(void);

/****************************************************************************/

/* A data structures used by the path translation routines below. */
struct name_translation_info {
    char substitute[PATH_MAX];
    char *original_name;
    int is_root;
};

/****************************************************************************/

extern int __translate_relative_path_name(char const **name_ptr, char *replace, size_t max_replace_len);
extern void __restore_path_name(char const **name_ptr, struct name_translation_info *nti);
extern int __translate_amiga_to_unix_path_name(char const **name_ptr, struct name_translation_info *nti);
extern int __translate_unix_to_amiga_path_name(char const **name_ptr, struct name_translation_info *nti);
extern int __translate_unix_to_amiga_command_name(char const **name_ptr, struct name_translation_info *nti);
extern int __translate_io_error_to_errno(LONG io_error);
extern void __print_termination_message(const char *termination_message);

/****************************************************************************/

extern int __execve_environ_init(char *const envp[]);
extern void __execve_environ_exit(char *const envp[]);

/****************************************************************************/

/*
 * The __execve_exit() function is called by execve() if the command
 * executed correctly and control should be returned to the shell. The
 * default behaviour is to eventually call exit(). You can, however,
 * replace __execve_exit() with a stub which does nothing at all. In
 * that case the execve() function will return control to the caller
 * instead.
 */

extern void __execve_exit(int return_code);

/*
 * wide char status structure
 */
struct _wchar {
    /* miscellaneous reentrant data */
    char *_strtok_last;
    _mbstate_t _mblen_state;
    _mbstate_t _wctomb_state;
    _mbstate_t _mbtowc_state;
    char _l64a_buf[8];
    int _getdate_err;
    _mbstate_t _mbrlen_state;
    _mbstate_t _mbrtowc_state;
    _mbstate_t _mbsrtowcs_state;
    _mbstate_t _wcrtomb_state;
    _mbstate_t _wcsrtombs_state;
};

/*
 * Forward declarations for stdio internals (full definitions in stdio_headers.h).
 * Only pointer types are used in _clib4, so forward declarations are sufficient.
 */
struct iob;
struct _glue;

/*
 * Initial _clib4 structure. This contains all fields used by current progream
 */

struct _clib4 {
    struct ExecIFace *IExec;    /* Main IExec interface */

    struct ElfIFace *IElf;

    struct Library *__LocaleBase;
    struct LocaleIFace *__ILocale;

    struct Library *__DiskfontBase;
    struct DiskfontIFace *__IDiskfont;

    struct Library *__TimezoneBase;
    struct TimezoneIFace *__ITimezone;

    struct Library *__SocketBase;
    struct SocketIFace *__ISocket;

    struct Library *__UserGroupBase;
    struct UserGroupIFace *__IUserGroup;

    /* CPU Family */
    uint32 cpufamily;
    uint32 hasAltivec;

    /* Used by setjmp/longjmp in main */
    jmp_buf __exit_jmp_buf;
    int __exit_value;

    /*
     * If set to TRUE, your program's process->pr_WindowPtr will be set to -1
     * when it starts. The process->pr_WindowPtr will be automatically restored
     * to the initial value before it exits.
     */
    BOOL __disable_dos_requesters;

    struct timeval clock;        /* Populated when clib starts with current time */
    struct rusage ru;            /* rusage struct used in rlimit function */
    struct _wchar *wide_status;    /* wide char functions status */

    /*
     * This variable controls the task priority of the program, when running.
     * It must be in the range -128..127 to be useful. By default, the task
     * priority will not be changed.
     */
    int __priority;

    char *__tzname[2];     /* Current timezone names.  */
    int __daylight;        /* If daylight-saving time is ever in use.  */
    long int __timezone;   /* Seconds west of UTC.  */
    int __dyntz;           /* Not used: the names are in __tzname_buf */
    struct SignalSemaphore *timezone_lock;

    /*
     * You can override the default break signal mask which is used by
     * __check_abort() and other functions. This must be done at link
     * time because the break signal checking is set up very early on
     * while the program startup code is preparing your code to be run.
     * In particular, this affects the socket I/O functionality which
     * configures the break signal only once. The default value of the
     * __break_signal_mask variable is SIGBREAKF_CTRL_C.
     */
    ULONG __break_signal_mask;

    /*
     * If set, Unix path names are translated to Amiga path
     * names (and the other way round). If you wish to disable this, set the
     * following variable to FALSE. Only the path name translation is affected
     * by setting this variable to FALSE. You will always get Unix-like behaviour
     * from certain functions regardless of whether the path names are translated
     * or not.
     */

    BOOL __unix_path_semantics;

    BOOL  __fully_initialized;
    int32_t __pipenum;
    void *__pipe_semaphore;
    short  __wof_mem_allocator_type;

    /* This is used with the dlopen(), dlclose() and dlsym() functions. */
    void  *__dl_root_handle; //Elf32_Handle
    int __elf_error_code;    // Elf32_Error

    /* This is the pointer to itself */
    struct Process *self;

    struct Locale *__default_locale;
    struct Locale *__locale_table[NUM_LOCALES];
    char __locale_name_table[NUM_LOCALES][MAX_LOCALE_NAME_LEN];
    char __lc_ctype[__LC_LAST];
    struct SignalSemaphore *locale_lock;

    /* used by setlocale */
    int _current_category;
    const char *_current_locale;
    int __mb_cur_max;

    /* used by tmpnam */
    int inc;

    /* Directories being scanned whose locks need to be freed when shutting down. */
    struct MinList __directory_list;
    struct SignalSemaphore *dirent_lock;

    /* Used by initstate/setstate */
    struct SignalSemaphore *__random_lock;
    int n;
    int i;
    int j;
    uint32_t *x;

    /* Used by rand_r */
    uint64_t __random_seed;

    /* Used by setitimer/getitimer */
    struct itimerval tmr_time;
    struct timeval tmr_start_time;
    struct Process *unused;  /* Old tmr_real_task pointer */

    /* Used for shared version library */
    int _errno;
    int _h_errno;

    /*
     * Defaults for path delimiter (":") and the shell search path
     * ("/gcc/bin:/SDK/C:/SDK/Local/C:/C:.") as used by the execvp()
     * function.
     */
    const char *__default_path_delimiter;
    const char *__default_path;

    /* Set this to FALSE to disable all Ctrl+C checking in the program. */
    BOOL __check_abort_enabled;

    /* The file handle table. */
    struct iob **__iob;
    int __num_iob;

    /* The file descriptor table. */
    struct fd **__fd;
    int __num_fd;

    /* This is filled in with a pointer to the name of the program being run. */
    char *__progname;
    BOOL free_program_name;

    char __current_path_name[PATH_MAX];

    /* Don't remove aligned otherwise you could have bad things on exit */
    struct AnchorPath *anchor __attribute__ ((aligned));

    /* This holds a mask of all signals whose delivery is currently blocked.
       The sigaddset(), sigblock(), sigprocmask() and sigsetmask() functions
       modify or query it. */
    int __signals_blocked;
    int local_signals_blocked;

    APTR stdio_lock;

    void *unused1;
    APTR __environment_pool;

    /* Names of files and directories to delete when shutting down. */
    struct MinList __unlink_list;
    struct SignalSemaphore __unlink_semaphore;

    /* Local timer I/O. */
    struct MsgPort *__timer_port;
    BOOL unused3;
	void *nti_argv0;  /* Used by arg_init() to save nti_argv0 (freed in arg_exit) */
    struct TimeRequest *__timer_request;
    struct Library *__TimerBase;
    struct TimerIFace *__ITimer;

    /* If the program's current directory was changed, here is where we find out about it. */
    BPTR __original_current_directory;
    BOOL __current_directory_changed;
    BOOL __unlock_current_directory;

    APTR __environment_lock;
    void *resolv_conf; //struct resolvconf

    /*
     * This variable can be set up to contain the minimum stack size the program
     * should be launched with. If the startup code finds that there is not enough
     * stack space available to start with, it will attempt to allocate more and
     * then proceed to run your program.
     *
     * If this variable is set to 0 (the default) then no stack size test will
     * be performed upon startup.
     */
    unsigned int __stack_size;

    UBYTE __shell_escape_character;

    char **__argv;
    int __argc;

    const char *__file_lock_semaphore_name;

    struct WBStartup *__WBenchMsg;
    BOOL __no_standard_io;

    /* The pointer to the data made by tgetent is left here for tgetnum, tgetflag and tgetstr to find.  */
    char *term_entry;

    /* CPU cache line size; used to align I/O buffers for best performance. */
    ULONG __cache_line_size;

    /* File init fields */
    struct MsgPort *old_console_task;
    BOOL restore_console_task;
    BOOL restore_streams;
    BPTR old_output;
    BPTR old_input;
    BPTR output;
    BPTR input;

    BOOL __environment_allocated;

    /*
     * The following variables are part of libnet.a, which provides for
     * a BSD-Unix-like socket networking API. Traditionally, only one process
     * at a time may use the underlying bsdsocket.library base, but with a
     * multithreaded application you may want all of them to share the same
     * library base. As of this writing there is one single TCP/IP stack which
     * supports this feature (Roadshow) and it must be enabled early on. If
     * this worked out well you can test through the following variable which
     * will be set to TRUE:
     */
    BOOL __can_share_socket_library_base;

    /*
     * The next global variable is also part of the thread-safe libnet.a and
     * indicates that the TCP/IP stack will call the functions __set_errno()
     * and __set_h_errno() when it modifies the global errno and h_errno
     * variables, respectively. If you want to save the error codes for each
     * of the Processes in your multithreaded application then you should
     * override these functions with your. The following variable will be
     * set to TRUE if the __set_errno() and __set_h_errno() functions will
     * be used to change the corresponding variables:
     */
    BOOL __thread_safe_errno_h_errno;

    /*
     * The unlink() and remove() functions in libunix.a may return success even
     * though deletion failed because the file/directory/link in question is still
     * reported as being "in use". This is the default behaviour. If you want the
     * deletion to fail instead, set '__unlink_retries' to FALSE.
     */
    BOOL __unlink_retries;

    /*
     * 'environ' is the default environment variable table as used by the execl(),
     * execv() and execvp() functions. This needs to be initialized before you
     * can use it. The table has the following form:
     *
     *    char ** environ =
     *    {
     *       "variable1=value",
     *       "variable2=value",
     *       NULL
     *    };
     *
     * Note that if you initialize the 'environ' table you will also have to
     * provide for a function which prepares its contents in execve() for use
     * by the command to be executed. That function is called
     * __execve_environ_init(). Should program execution fail, you need to
     * clean up after what __execve_environ_init() set up. To do this, call
     * __execve_environ_exit(). There are stubs in clib4 for these functions
     * which essentially do nothing at all. You will have to implement these
     * yourself if you want to use them.
     */
    char **__environment;

    /*
     * If you link against libunix.a then the default command line processing
     * function will attempt to expand every single wildcard parameter on the
     * command line into a series of file and directories names matching the
     * wildcards. The idea is to provide functionality which on Unix the
     * shell is responsible for. On AmigaDOS the shell commands need to perform
     * the expansion. However, if you are mixing AmigaDOS commands which expand
     * wildcard patterns with a shell that already does the job, you may run into
     * big trouble. To disable the expansion, declare the global variable named
     * "__expand_wildcard_args" in your code and have it set to FALSE. Because
     * the program startup code checks this variable early on, its value must
     * be available at that time, i.e. you cannot just set it differently in
     * your code lateron because by that time the startup code will have already
     * checked it.
     *
     * Note that the startup code will disable wildcard expansion if the local
     * shell environment variable "DISABLE_COMMANDLINE_WILDCARD_EXPANSION"
     * is set.
     */
    BOOL __expand_wildcard_args;

    signal_handler_t __signal_handler_table[NSIG];

    float __infinity;
    float __nan;
    int _gamma_signgam;

    BOOL __root_mode;
    int __root_uid;
    int __root_gid;
    int __root_euid;
    int __root_egid;

    /* atexit() - 32 functions are the minimum required by ISO 'C'. */
    struct ExitTrapNode exit_node_table[32];
    struct MinList exit_trap_list;
    size_t num_exit_nodes_used;
    BOOL atexit_blocked;

    struct arc4_stream rs;
    int rs_initialized;
    int rs_stired;
    int arc4_count;
    int rs_data_available;
    struct {
        struct timeval tv;
        pid_t pid;
        uint8_t rnd[KEYSIZE];
    } rdat;

    struct LocalVariable *__lv_root;

    int indent_level;
    int __debug_level;
    int previous_debug_level;

    struct StackSwapStruct stack_swap_struct;

    /* Wof Allocator memory semaphore */
    // struct SignalSemaphore *memory_semaphore;
    APTR memory_mutex;
    
    int pipenum;

    /* gettext */
    struct SignalSemaphore *gettext_lock;
    struct mofile_s *g_mofile;
    char gettext_domain[NAME_MAX];
    void *volatile bindings;

    /* getrandom */
    int randfd[2];

    unsigned char __ctype_table[2 * 128];

    /* termcap  */
    short __ospeed;
    /* If OSPEED is 0, we use this as the actual baud rate.  */
    int __tputs_baud_rate;
    char __PC;
    char *__UP;
    char *__BC;

    /* Syslog stuff */
    int syslog_openlog_flags;
    int syslog_mask;
    int syslog_facility;
    char syslog_ident[35];
    FILE *syslog_fd;

    /* Current process id */
    int processId;
    char *uuid;

    BPTR error;
    BPTR old_error;

    /* termcap */
    char tgoto_buf[50];

    struct __res_state _res_state;

    /* ttyname */
    char tty_file_name[_POSIX_TTY_NAME_MAX];

    /* Set of current actions.  If sa_handler for an entry is NULL, then
     * that signal is not currently handled by the sigaction handler.
     */
    struct sigaction action_array[NSIG];

    int __children;
    int __was_sig;

    uint32_t allocated_memory_by_malloc;
    APTR _iob_pool;

    int local_raised_signals_blocked;
    int isTZSet;

    struct DebugIFace *__IDebug;

	unsigned int __machine_type;
	struct MinList tmr_real_list;  /* List of TimerNode structures */
	unsigned char *__command_line_ptr;  /* Pointer to allocated command line string (for deallocation) */

	/* Custom signals */
	int8_t _interrupting_alarm_signal_num;
	uint32_t _interrupting_alarm_signal;

	/* External destructors for -nostartfiles executables 
	 * Automatically discovered and called in libClose()
	 */
	void (**__external_dtors)(void);
	BOOL __external_dtors_called;
	
	/* Flag to track if call_main() was executed (normal executable)
	 * If FALSE, we're in a -nostartfiles executable and need to call destructors in libClose()
	 */
	BOOL __call_main_executed;

    APTR resolv_lock;                     /* guards resolv_conf and resolv_search */
    struct SignalSemaphore *socket_lock;  /* serialize bsdsocket.library calls across threads */
    void *dns_cache;   //struct dns_cache
    char resolv_search[256];

    BOOL __exit_jmp_buf_valid;
    int   __lib_open_count;      /* per-process OpenLibrary reference count */

    /*
     * Per-process SHM attachment tracking.
     * When this process calls shmat(), the segment ID and address are recorded here.
     * On shmdt() the entry is removed.  If the process exits without detaching,
     * libClose() walks this table and auto-detaches all remaining segments,
     * preventing dangling nattach counts and resource leaks in the global
     * Clib4Resource keymap.
     */
#define __SHM_TRACKING_MAX 32
    struct {
        int  id;     /* SHM segment ID (-1 = unused) */
        void *addr;  /* Attached address */
    } __shm_tracking[__SHM_TRACKING_MAX];
    int __shm_tracking_count;

    /*
     * New stdio fields for the newlib-inspired I/O rewrite.
     * These support the glue-list stream allocation model.
     */
    int __stdio_initialized;            /* Non-zero after __sinit() has run */

    /*
     * Per-process stdio streams and glue-list root.
     * Replaces the shared globals __sf[3] and __sglue from findfp.c.
     * Each process that opens clib4.library gets its own iob structs and
     * glue root, preventing child processes from corrupting the parent's
     * stdin/stdout/stderr buffers.
     */
    struct iob   *__sf[3];              /* per-process stdin/stdout/stderr iob pointers */
    struct _glue *__sglue;              /* per-process root glue node for FILE slots */

    /*
     * Cached pointer to the global Clib4Resource.
     * Initialized once in stdlib_memory_init to avoid repeated OpenResource() calls
     * in malloc/free hot path. The resource itself is shared across all processes,
     * but each process caches its own pointer for fast access.
     */
    struct Clib4Resource *__clib4_resource;

    /*
     * Permanent "anchor" handle for the libc DSO (PROGDIR:SObjs/libc.so /
     * PROGDIR:libc.so).  Opened once in call_main() and closed after all
     * process destructors have run.  This prevents user code (e.g. ctypes
     * calling dlclose) from driving the ELF loader's reference count to zero
     * and unloading libc.so before the process DTOR list (which contains
     * function pointers into libc.so) has been walked.
     */
    void  *__dl_libc_anchor;

    /*
     * Per-process wmem allocator. Created in stdlib_memory_init and
     * destroyed in libClose when the process closes the library. Keeping
     * the allocator per-process (instead of the old system-wide singleton
     * stored in Clib4Resource) guarantees that all memory malloc'd and
     * never freed by a program is returned to the system as soon as that
     * program exits, instead of staying allocated until the last clib4
     * process terminates.
     * pthread threads share the parent's _clib4 (via pr_UID) and therefore
     * share this allocator, protected by memory_mutex.
     */
    void  *__wmem_allocator;

    /* Serialises the lazy OpenLibrary() of usergroup.library. See
     * __ensure_usergroup_library() in usergroup/init_exit.c. Kept last in the
     * structure so that no existing field changes offset. */
    struct SignalSemaphore *usergroup_lock;

    /* Guards dns_cache. A semaphore rather than a mutex because cache lookups
     * are read-only and take it shared: that is the hot path of getaddrinfo()
     * and there is no point serialising resolvers that only read. */
    struct SignalSemaphore *dns_cache_lock;

    /* This process' live mmap() allocations (struct mmap_record list, see
     * posix/mmap_internal.h). Per process: it used to be a library global,
     * so the exit-time cleanup of any process freed the mappings of all the
     * others. pthread threads share it with their parent, like the
     * allocator, protected by memory_mutex. */
    void *__mmap_records;

    /* Ending the process from a thread other than the main one (exit(),
     * _exit(), abort() on a pthread). _exit() there records the exit value,
     * sets __exit_requested and calls __thread_exit_hook, which libpthread
     * sets at its start (__pthread_exit_from_exit): it wakes the main thread
     * it recorded with SIGBREAKF_CTRL_C and ends the calling thread as
     * pthread_exit() does, so its joiner is released. The main process
     * leaves through its own exit path at its next __check_abort_f() or
     * pthread_join(). Without libpthread, _exit() wakes `self` and removes
     * the task as before. Kept last so that no existing field changes
     * offset. */
    void (*__thread_exit_hook)(void);
    volatile int __exit_requested;

    /* The results of localtime() and gmtime(), one of each per program.
     * localtime()'s tm_zone names this program's own zone string, so the
     * structure that holds it must go away with the program. */
    struct tm __localtime_tm;
    struct tm __gmtime_tm;

    /* poll() and select() are cancellation points, as POSIX wants. libpthread
     * sets these at its start: __thread_cancel_pending_hook() tells whether
     * the calling thread has a cancellation pending (and enabled), and
     * __thread_testcancel_hook() acts on it, like pthread_testcancel(). The
     * waiting loops in __select() check the first on every pass, leave with
     * EINTR, and call the second once their buffers are freed. exit() cancels
     * every thread before it joins them, so a thread parked in poll(-1)
     * (GLib's worker thread, for one) no longer keeps the process from
     * ending. Without libpthread both stay NULL. */
    int (*__thread_cancel_pending_hook)(void);
    void (*__thread_testcancel_hook)(void);

    /* errno is per thread (POSIX): libpthread sets this to a function that
     * gives the calling thread's own errno, or NULL for the main process and
     * any task that is no pthread; those use _errno above. */
    int *(*__thread_errno_hook)(void);
    /* Signals another process sent with kill() (1 << signal, as sigmask()), other than
     * the ones that map to Ctrl-C. The main process raises them at its next
     * __check_abort_f(): any select()/poll() pass, I/O loop and the like. */
    volatile uint32 __kill_pending;
    /* Threads waiting in select()/poll() for input on a pipe() of this
     * process (struct pipe_waiter, guarded by __pipe_semaphore). A write to
     * such a pipe, or closing its write end, signals the ones that wait on
     * it (__pipe_ring()), so they need not poll for it tick by tick. */
    struct MinList __pipe_waiters;

    /* Guards tmr_real_list, the timer state in its nodes, and __sigwaiters */
    void *__itimer_semaphore;
    /* Threads in sigtimedwait()/sigwait()/sigwaitinfo() (struct __sigwaiter on
     * their stacks). raise() of a signal they wait for, which is blocked so
     * that it stays pending, signals them. */
    struct MinList __sigwaiters;
    /* clib4.library's own way to remove the calling thread's ITIMER_REAL
     * timer: libpthread.a calls it when a thread ends. */
    void (*__itimer_kill)(void);

    /* Signal bit of the main process that kill() from another program sets
     * after it marked __kill_pending: pause(), sigsuspend(), the sleeps,
     * sigtimedwait() and select()/poll() of the main process wait for it as
     * well, so that the signal ends them at once (0: none could be
     * allocated, the signal waits for __check_abort_f()). */
    uint32_t __kill_wake_signal;

    /* CPU time: the main task's count, and clib4.library's functions that
     * start and stop counting the calling task in a record (libpthread does
     * it for each thread, whose ThreadInfo begins with one). libpthread sets
     * __cpu_threads_hook to a function that gives the ticks of all threads
     * but the main one, ended ones included; NULL without libpthread. Kept
     * last so that no existing field changes offset. */
    struct __cpu_clock __cpu_main;
    BOOL (*__cpu_count_start)(struct __cpu_clock *cc);
    void (*__cpu_count_stop)(struct __cpu_clock *cc);
    uint64 (*__cpu_threads_hook)(void);
    /* Where bsdsocket.library writes its errno once the stack sets errno
     * through the error hook instead (__thread_safe_errno_h_errno). The
     * stack writes this variable after every call, failed or not, from
     * every task that shares the program's socket base, so it must not be
     * any task's errno. Nothing reads it. Kept last so that no existing
     * field changes offset. */
    LONG __socket_errno_sink;
    /* The time zone names __tzname[0] and __tzname[1] point to. The buffers
     * keep their address for the life of the program and tzset() only
     * rewrites their contents, so copies of the pointers (libc's tzname[],
     * localtime()'s tm_zone) stay valid and current. Kept last so that no
     * existing field changes offset. */
    char __tzname_buf[2][TZNAME_MAX + 1];

    /* The encoding of the LC_CTYPE category, which _current_locale points
     * to, and the name setlocale(LC_ALL, NULL) returns. Kept last so that
     * no existing field changes offset. */
    char __locale_ctype_encoding[LOCALE_ENCODING_LEN];
    char __locale_all_name[LOCALE_ALL_NAME_LEN];

    /* <ctype.h> in this process' LC_CTYPE (ctype/ctype_locale.c): the
     * classes of the values -128..255 (__ctype_class_table[128 + c]; -1 is EOF,
     * so always 0) and the case maps of tolower()/toupper(). setlocale()
     * rewrites them in place; a program's __ctype_ptr points into the
     * table (__get_ctype_table()). Kept last so that no existing field
     * changes offset. */
    char __ctype_class_table[128 + 256];
    unsigned char __ctype_lower[256];
    unsigned char __ctype_upper[256];
    /* How many files, locks and scans of this program are in the ARiAOS4
     * kernel's ledger now (shared_library/reap.c). Used by ARiAOS4 builds
     * only, but present in every build, so that struct _clib4 has the same
     * layout everywhere. */
    volatile uint32 __reap_tracked;
    /* The task priority at this program's start, put back when it ends. */
    int32 __old_priority;
    /* Where usergroup.library writes its errno (UGT_ERRNOLPTR). The library
     * keeps one address for every task of the program, so it must not be
     * any task's errno: each call clears and reads it under usergroup_lock
     * and passes an error on to the calling task's errno
     * (usergroup/usergroup_headers.h). */
    LONG __usergroup_errno;

    /* Count the signals delivered to a handler of this program: all of
     * them (select() and poll() fail with EINTR after any), and those whose
     * handler was installed without SA_RESTART (a blocking pipe read or
     * write fails with EINTR only after one of those, and starts again
     * after the others). A call that waits notes them before it waits. */
    volatile uint32_t __signals_caught;
    volatile uint32_t __signals_interrupting;

    /* The calls into the library in which a thread can wait for long tell
     * libpthread, which sets this at its start, when such a wait begins and
     * when it is over (THREAD_*, stdlib_protos.h). That way the exit knows when
     * all the threads that are left wait, and can end them there. Without
     * libpthread it stays NULL. */
    int (*__thread_wait_hook)(int op);
    /* Not 0 while this program reports a failed assert(): one that fails in
     * the meantime (in a SIGABRT handler, or while the message is printed)
     * is not reported again. The report ends the program and leaves this
     * set, so it belongs to the program and not to the library. */
    int __assertion_active;
    /* The message that abort() and an unhandled SIGINT, SIGTERM or SIGKILL
     * print is out: once for each program. */
    BOOL __termination_message_printed;
    /* What functions keep from one call to the next, or return a pointer to.
     * The library has one copy of its static data for all the programs that
     * run, so none of this may be static: two programs would overwrite each
     * other's results, and a new one would find what the last one left.
     * The threads of a program share it, as POSIX allows for these. */
    mode_t __umask_value;                  /* umask() */
    char *__strtok_last;                   /* strtok() */
    void *__hsearch_table[2];              /* hcreate(), hsearch(), hdestroy(): struct hsearch_data */
    unsigned short __rand48_state[7];      /* drand48() and its family */
    unsigned short __rand48_old[3];        /* seed48() */
    unsigned int __c16rtomb_state;
    mbstate_t __mbrtoc16_state;
    mbstate_t __mbrtoc32_state;
    int __flush_mode;                      /* __flush_all_files(), under stdio_lock */
    char **__setenv_table;                 /* The table setenv() allocated last */
    unsigned char *__quote_vector;         /* The quoted words of the command line */
    size_t __quote_vector_size;
    uint32_t __encrypt_key[2][16];         /* setkey(), encrypt(): struct expanded_key */
    char *__langinfo_codeset;              /* nl_langinfo() */
    char __langinfo_yesexpr[8];
    char __langinfo_noexpr[8];
    char __langinfo_crncystr[16];
    struct lconv __lconv;                  /* localeconv() */
    void *__servbyname[4];                 /* struct servent and its aliases */
    char *__servbyname_aliases[2];
    void *__servbyport[4];
    long __servbyport_aliases[32 / sizeof(long)];
    char __inet_ntoa_buf[16];
    char __ether_ntoa_buf[18];
    unsigned char __ether_aton_buf[6];
    char __hstrerror_buf[80];
    char __strerror_buf[80];
    char __asctime_buf[40];
    char __l64a_buf[7];
    char __ecvt_buf[16];
    char __crypt_buf[128];
    char __tmpnam_buf[L_tmpnam];
    char __getlogin_buf[LOGIN_NAME_MAX];
    char __basename_buf[PATH_MAX];
    char __dirname_buf[PATH_MAX];
    /* Kept last so that no existing field changes offset. */
    char __execfullname_buf[PATH_MAX];
    /* The sampling profiler while it runs (debug/sampler.c). Kept last so
     * that no existing field changes offset. */
    void *__sampler;
};

/* The ticks in CC, the record of a task that is not running now: read again
 * if a switch came in between. */
static inline uint64
__cpu_clock_ticks(const struct __cpu_clock *cc) {
    uint32 switches;
    uint64 total;

    do {
        switches = cc->switches;
        total = cc->total;
    } while (switches != cc->switches);

    return total;
}

extern BOOL __cpu_clock_start(struct __cpu_clock *cc);
extern void __cpu_clock_stop(struct __cpu_clock *cc);
extern void __cpu_time(struct _clib4 *__clib4, BOOL thread, struct timespec *ts);
extern void __cpu_time_resolution(struct timespec *ts);

#ifndef __getClib4
extern struct _clib4 *__getClib4(void);
#endif

#undef __CLIB4
#define __CLIB4 __getClib4()

/*
 * Two functions control how this library uses the locale.library API to
 * perform string collation, character and time conversion, etc.
 *
 * __locale_init() opens locale.library and attempts to open the default
 * locale. If it succeeds, it will return 0 and -1 otherwise.
 *
 * __locale_exit() releases the default locale and closes locale.library.
 */
extern int __locale_init(struct _clib4 *__clib4);
extern void __locale_exit(struct _clib4 *__clib4);

__END_DECLS

#endif /* _DOS_H */
