#define __NOLIBBASE__
#define __NOGLOBALIFACE__
#define shared_comp
#undef __USE_INLINE__

#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/elf.h>
#include <proto/expansion.h>
#include <proto/locale.h>
#include <proto/timer.h>
#include <proto/timezone.h>

#include <arpa/inet.h>
#include <argz.h>
#include <assert.h>
#include <complex.h>
#include <crypt.h>
#include <ctype.h>
#include <dirent.h>
#include <dlfcn.h>
#include <envz.h>
#include <err.h>
#include <fcntl.h>
#include <fnmatch.h>
#include <ftw.h>
#include <getopt.h>
#include <glob.h>
#include <grp.h>
#include <iconv.h>
#include <ifaddrs.h>
#include <langinfo.h>
#include <libgen.h>
#include <locale.h>
#include <malloc.h>
#include <math.h>
#include <netdb.h>
#include <nl_types.h>
#include <poll.h>
#include <pthread.h>
#include <pwd.h>
#include <regex.h>
#include <resolv.h>
#include <search.h>
#include <semaphore.h>
#include <setjmp.h>
#include <signal.h>
#include <stdio.h>
#include <stdio_ext.h>
#include <stdlib.h>
#include <string.h>
#include <termcap.h>
#include <termios.h>
#include <tgmath.h>
#include <time.h>
#include <uchar.h>
#include <ulimit.h>
#include <unistd.h>
#include <utime.h>
#include <wchar.h>
#include <wctype.h>
#include <wctype.h>
#include <sys/byteswap.h>
#include <errno.h>
#include <sys/file.h>
#include <sys/iconvnls.h>
#include <sys/ipc.h>
#include <sys/mman.h>
#include <sys/mount.h>
#include <sys/msg.h>
#include <sys/resource.h>
#include <sys/sem.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/syslog.h>
#include <sys/systeminfo.h>
#include <sys/time.h>
#include <sys/timeb.h>
#include <sys/times.h>
#include <sys/types.h>
#include <sys/utsname.h>
#include <sys/uio.h>

#include "../dos.h"
#include "c.lib_rev.h"

#include "clib4.h"
#include "uuid.h"

#include "stdlib_memory.h"
#include "debug/sampler.h"
#include "interface.h"
#ifdef __SPE__
#include "classic_abi.h"
#endif
#include "stdlib_protos.h"

#ifndef _STDLIB_CONSTRUCTOR_H
#include "stdlib_constructor.h"
#endif /* _STDLIB_CONSTRUCTOR_H */

#include "reap.h"
#include "../usergroup/group_list.h"

/* This is variable defines where to start to bind unix local ports using inet addresses */
struct UnixSocket {
    int            port;
    struct fd     *fd;
#ifdef ARIAOS4
    struct _clib4 *owner;
#endif
    char           name[PATH_MAX];
};

#ifndef _STRING_HEADERS_H
#include "string_headers.h"
#endif /* _STRING_HEADERS_H */

extern int __set_current_path(const char * path_name);

#if !defined(__arm__) && !defined(__aarch64__)
/* The loader puts the writable segment at the start of a page, whatever the
   low bits of its address in the file are. With .ctors first and aligned to
   4 only, all data would be up to 12 bytes off its alignment: a fault for
   the SPE's evldd, the wrong 16 bytes for AltiVec's lvx. So the segment has
   to start at a multiple of 16; this adds no data to it. */
__asm__(".section .ctors,\"aw\",@progbits\n\t.balign 16\n\t.previous");
#endif

struct ExecBase *SysBase = 0;
struct ExecIFace *IExec = 0;

struct Library *DOSBase = 0;
struct DOSIFace *IDOS = 0;

struct ElfIFace *__IElf = 0;
struct Library *__ElfBase = 0;

struct TimeRequest *TimeReq = 0;
struct TimerIFace *ITimer = 0;

struct Library *__UtilityBase = 0;
struct UtilityIFace *__IUtility = 0;

struct Clib4IFace *IClib4 = 0;
#ifdef __SPE__
/* The "spe" interface; IClib4 is "main", with classic ABI entry points */
static struct Clib4IFace *ISpeClib4 = 0;
#endif
struct Clib4Library *Clib4Base = 0;

const struct Resident RomTag;

#define LIBPRI 0
#define LIBNAME "clib4.library"

#define ENVBUF 256
#define ENVIRON_SIZE  4096

static struct TimeRequest *openTimer(uint32 unit);
static void closeTimer(struct TimeRequest *tr);
static int32 getDebugLevel(struct ExecBase *sysbase);

extern void reent_exit(struct _clib4 *__clib4);
extern BOOL reent_init(struct _clib4 *__clib4, BOOL fallback);

#if DEBUG == 1
#undef D
#define D(x) (x)
#undef DebugPrintF
#define bug IExec->DebugPrintF
#else
#   ifdef D
#       undef D
#   endif // D
#define D(x) ;
#endif // DEBUG

/* Entry point of the library object. Run as a command it fails: the library is
 * opened, never started. Same on every architecture. */
int32
_start(STRPTR args, int32 arglen, struct ExecBase *sysbase) {
    (void) (args);
    (void) (arglen);
    (void) (sysbase);

    return RETURN_FAIL;
}

struct envHookData {
    uint32_t env_size;
    uint32_t allocated_size;
    struct _clib4 *r;
};

static char *empty_env[1] = {NULL};

/* clib4 initialization functions, called directly in a fixed order that
 * matches the historical constructor priorities (see stdlib_constructor.h).
 * No constructor/destructor attributes are used anymore, so no other
 * library with a same or lower constructor priority can run in between
 * clib4's own initialization steps. */
static void
clib4_init(void) {
    SHOWMSG("Calling stdlib_memory_init");
    stdlib_memory_init();          /* STDLIB - memory allocator */

    SHOWMSG("Calling stdio_init");
    stdio_init();                  /* STDIO */

    SHOWMSG("Calling stdio_file_init");
    stdio_file_init();             /* FILE - standard I/O streams */

    SHOWMSG("Calling math_init");
    math_init();                   /* MATH */

    SHOWMSG("Calling socket_init");
    socket_init();                 /* SOCKET */

    SHOWMSG("Calling locale_init");
    locale_init();                 /* CLIB */

    SHOWMSG("Calling usergroup_init");
    usergroup_init();              /* CLIB */

    SHOWMSG("Calling timezone_init");
    timezone_init();               /* CLIB */

    SHOWMSG("Calling unistd_init");
    unistd_init();                 /* CLIB */

    SHOWMSG("Calling timer_init");
    timer_init();                  /* CLIB - must run before clock_init (gettimeofday) */

    SHOWMSG("Calling clock_init");
    clock_init();                  /* CLIB */

    SHOWMSG("Calling dirent_init");
    dirent_init();                 /* CLIB */
}

/* clib4 cleanup functions, called in the exact reverse order of clib4_init() */
static void
clib4_exit(void) {
    SHOWMSG("Calling dirent_exit");
    dirent_exit();                 /* CLIB */

    SHOWMSG("Calling timer_exit");
    timer_exit();                  /* CLIB */

    SHOWMSG("Calling unistd_exit");
    unistd_exit();                 /* CLIB */

    SHOWMSG("Calling __wildcard_expand_exit");
    __wildcard_expand_exit();      /* CLIB */

    SHOWMSG("Calling __chdir_exit");
    __chdir_exit();                /* CLIB */

    SHOWMSG("Calling __setenv_exit");
    __setenv_exit();               /* CLIB */

    SHOWMSG("Calling dcngettext_exit");
    dcngettext_exit();             /* CLIB */

    SHOWMSG("Calling timezone_exit");
    timezone_exit();               /* CLIB */

    SHOWMSG("Calling usergroup_exit");
    usergroup_exit();              /* CLIB */

    SHOWMSG("Calling locale_exit");
    locale_exit();                 /* CLIB */

    SHOWMSG("Calling socket_exit");
    socket_exit();                 /* SOCKET */

    SHOWMSG("Calling stdio_exit");
    stdio_exit();                  /* STDIO */

    SHOWMSG("Calling stdlib_memory_exit");
    stdlib_memory_exit();          /* STDLIB - memory allocator, always last */
}

static void
_end_ctors(void (*__DTOR_LIST__[])(void)) {
    int i = 1;

    while (__DTOR_LIST__[i]) {
        D(("Calling dtor %ld", i));
        __DTOR_LIST__[i++]();
    }
}

static uint32
copyEnvironment(struct Hook *hook, struct envHookData *ehd, struct ScanVarsMsg *message) {
    DECLARE_UTILITYBASE();

    if (message == NULL || message->sv_Name == NULL || IUtility->Strlen(message->sv_Name) == 0) {
        return 0;  // continue search
    }

    if (IUtility->Strlen(message->sv_GDir) <= 4) {
        /* env_size is the bytes in use, with the NULL that ends the table */
        if (ehd->env_size + sizeof(char *) > ehd->allocated_size) {
            char **table = realloc(ehd->r->__environment, ehd->allocated_size + ENVIRON_SIZE);
            if (table == NULL) {
                return 1;  // the variables copied so far stay
            }
            IUtility->ClearMem((char *) table + ehd->allocated_size, ENVIRON_SIZE);
            ehd->r->__environment = table;
            ehd->allocated_size += ENVIRON_SIZE;
        }
        uint32 size = IUtility->Strlen(message->sv_Name) + 1 + message->sv_VarLen + 1 + 1;
        char *buffer = (char *) IExec->AllocVecPooled(ehd->r->__environment_pool, size);
        if (buffer == NULL) {
            return 1;
        }

        IUtility->SNPrintf(buffer, size - 1, "%s=%s", message->sv_Name, message->sv_Var);
        SHOWMSG(buffer);
        /* by index: the table may have moved */
        ehd->r->__environment[ehd->env_size / sizeof(char *) - 1] = buffer;
        ehd->env_size += sizeof(char *);
    }
    return 0;
}

static void
makeEnvironment(struct _clib4 *__clib4) {
    char varbuf[8] = {0};
    uint32 flags = 0;

    ENTER();

    if (IDOS->GetVar("EXEC_IMPORT_LOCAL", varbuf, sizeof(varbuf), GVF_LOCAL_ONLY) > 0) {
        flags = GVF_LOCAL_ONLY;
    }

    __clib4->__environment = (char **) calloc(ENVIRON_SIZE, 1);
    if (!__clib4->__environment)
        return;

    flags |= GVF_SCAN_TOPLEVEL;

    __clib4->__environment_pool = IExec->AllocSysObjectTags(ASOT_MEMPOOL,
                                                     ASOPOOL_Puddle,	ENVIRON_SIZE,
                                                     ASOPOOL_Threshold,	ENVIRON_SIZE,
                                                     TAG_DONE);
    if (__clib4->__environment_pool) {
        struct Hook *hook = IExec->AllocSysObjectTags(ASOT_HOOK,
                                               ASOHOOK_Entry, copyEnvironment,
                                               TAG_DONE);
        if (hook != NULL) {
            struct envHookData ehd = {sizeof(char *), ENVIRON_SIZE, __clib4};
            IDOS->ScanVars(hook, flags, &ehd);
            IExec->FreeSysObject(ASOT_HOOK, hook);
        }
    } else {
        /* Failed to allocate pool, cleanup */
        free(__clib4->__environment);
        __clib4->__environment = NULL;
        LEAVE();
        return;
    }

    __clib4->__environment_lock = __create_recursive_mutex();
    LEAVE();
}

static void freeEnvironment(struct _clib4 *__clib4) {
    if (__clib4->__environment_pool != NULL) {
        IExec->FreeSysObject(ASOT_MEMPOOL, __clib4->__environment_pool);
        __clib4->__environment_pool = NULL;
    }
    if (__clib4->__environment_lock != NULL) {
        __delete_mutex(__clib4->__environment_lock);
        __clib4->__environment_lock = NULL;
    }
    free(__clib4->__environment);
    __clib4->__environment = NULL;
}

/* Try to find external CTOR/DTOR lists from the executable
 * This allows automatic handling of C++ destructors for -nostartfiles executables
 */
static void
find_external_ctors_dtors(struct _clib4 *__clib4) {
    BPTR segment_list = IDOS->GetProcSegList(NULL, GPSLF_RUN | GPSLF_SEG);
    if (segment_list == BZERO) {
        D(bug("find_external_ctors_dtors: GetProcSegList returned ZERO\n"));
        return;
    }

    Elf32_Handle hSelf = NULL;
    int ret = IDOS->GetSegListInfoTags(segment_list, GSLI_ElfHandle, &hSelf, TAG_DONE);
    if (ret != 1 || hSelf == NULL) {
        D(bug("find_external_ctors_dtors: Could not get ELF handle\n"));
        return;
    }

    /* Try to find __DTOR_LIST__ symbol in the executable using SymbolQuery */
    struct Elf32_SymbolQuery query;
    
    query.Flags = ELF32_SQ_BYNAME;
    query.Name = "__DTOR_LIST__";
    query.NameLength = 0;
    query.Value = 0;
    query.Found = FALSE;
    
    ULONG found = __IElf->SymbolQuery(hSelf, 1, &query);
    
    if (found > 0 && query.Found) {
        __clib4->__external_dtors = (void (**)(void))query.Value;
        __clib4->__external_dtors_called = FALSE;
        D(bug("find_external_ctors_dtors: Found __DTOR_LIST__ at 0x%08lx\n", query.Value));
    } else {
        D(bug("find_external_ctors_dtors: __DTOR_LIST__ symbol not found\n"));
        __clib4->__external_dtors = NULL;
    }
}

/* Legacy function kept for compatibility but now does nothing
 * Destructors are automatically discovered in libOpen()
 */
void
__call_external_dtors(void (**__DTOR_LIST__)(void)) {
    (void)__DTOR_LIST__;
    /* This function is now a no-op since we auto-discover and call dtors in libClose() */
    D(bug("__call_external_dtors: Called but ignored (auto-discovery enabled)\n"));
}

static void closeLibraries() {
    if (TimeReq != NULL) {
        closeTimer(TimeReq);
        TimeReq = NULL;
    }

    if (__UtilityBase != NULL) {
        IExec->CloseLibrary(__UtilityBase);
        __UtilityBase = NULL;
    }

    if (__IUtility != NULL) {
        IExec->DropInterface((struct Interface *) __IUtility);
        __IUtility = NULL;
    }

    if (__ElfBase != NULL) {
        IExec->CloseLibrary(__ElfBase);
        __ElfBase = NULL;
    }

    if (__IElf != NULL) {
        IExec->DropInterface((struct Interface *) __IElf);
        __IElf = NULL;
    }

    if (DOSBase != NULL) {
        IExec->CloseLibrary(DOSBase);
        DOSBase = NULL;
    }

    if (IDOS != NULL) {
        IExec->DropInterface((struct Interface *) IDOS);
        IDOS = NULL;
    }
}

#if !defined(__arm__) && !defined(__aarch64__)
/* Select the functions optimized for the CPU in the interface iface.
 * PowerPC only: the CPU-family vectors (AltiVec, SPE, 4xx). ARM keeps the generic ones. */
static void
selectCpuFunctions(struct Clib4IFace *iface, const struct Clib4Resource *res) {
    switch (res->cpufamily) {
#ifdef __SPE__
        case CPUFAMILY_E500:
            D(bug("(libOpen) Using SPE family functions\n"));
            iface->setjmp = setjmp_spe;
            iface->longjmp = longjmp_spe;
            iface->_longjmp = _longjmp_spe;
            iface->_setjmp = _setjmp_spe;
            iface->__sigsetjmp = __sigsetjmp_spe;
            iface->siglongjmp = siglongjmp_spe;
            iface->strlen = __strlen_e500;
            iface->strcpy = __strcpy_e500;
            iface->strcmp = __strcmp_e500;
            iface->memcmp = __memcmp_e500;
            break;
#endif
        case CPUFAMILY_4XX:
            D(bug("(libOpen) Using 4XX family functions\n"));
            iface->strlen = __strlen440;
            iface->strcpy = __strcpy440;
            iface->strcmp = __strcmp440;
            iface->memcmp = __memcmp440;
            iface->memchr = __memchr440;
            iface->strncmp = __strncmp440;
            iface->strrchr = __strrchr440;
            iface->strchr = __strchr440;
            break;
        default:
            if (res->altivec) {
                D(bug("(libOpen) Using Altivec family functions\n"));
                iface->setjmp = setjmp_altivec;
                iface->longjmp = longjmp_altivec;
                iface->strcpy = vec_strcpy;
                iface->memcmp = vec_memcmp;
                iface->bzero = vec_bzero;
                iface->bcopy = vec_bcopy;
#ifdef SLOWER_ALTIVEC_FUNCTIONS
                iface->memchr = vec_memchr;
                iface->strchr = vec_strchr;
#else
                iface->strchr = glibc_strchr; // glibc_strchr is faster than ppc one on qemu/G4
#endif
            } else {
                D(bug("(libOpen) Using default family functions\n"));
            }
    }
}
#endif

/* Whether the process has opened the library before and not closed it
   again: libOpen() enters one node for each such process and libClose()
   removes it. */
static BOOL
processHasNode(struct Clib4Resource *res, uint32 pid) {
    BOOL found = FALSE;
    size_t iter = 0;
    void *item;

    IExec->ObtainSemaphore(&res->mapLock);

    while (hashmap_iter(res->children, &iter, &item)) {
        const struct Clib4Node *node = item;

        if (node->pid == pid) {
            found = TRUE;
            break;
        }
    }

    IExec->ReleaseSemaphore(&res->mapLock);

    return found;
}

struct Clib4Library *libOpen(struct LibraryManagerInterface *Self, uint32 version) {
    if (version > VERSION) {
        return NULL;
    }

    struct Clib4Library *libBase = (struct Clib4Library *) Self->Data.LibBase;
    if (!IClib4) {
        D(bug("(libOpen) IClib4 is NULL. Get interface\n"));
        IClib4 = (struct Clib4IFace *) IExec->GetInterface((struct Library *) libBase, "main", 1, NULL);
        D(bug("(libOpen) DropInterface\n"));
        IExec->DropInterface((struct Interface *)IClib4);
    }
#ifdef __SPE__
    if (!ISpeClib4) {
        ISpeClib4 = (struct Clib4IFace *) IExec->GetInterface((struct Library *) libBase, "spe", 1, NULL);
        IExec->DropInterface((struct Interface *)ISpeClib4);
        /* Where the "main" interface finds the classic caller's floating point registers */
        __classic_abi_init();
        D(bug("(libOpen) Classic floating point registers %s\n",
              __classic_fprs_direct ? "through SPRG7" : "through stfd and lfd"));
    }
#endif

    ++libBase->libNode.lib_OpenCnt;
    libBase->libNode.lib_Flags &= ~LIBF_DELEXP;

    DECLARE_UTILITYBASE();

	struct Library *ExpansionBase = IExec->OpenLibrary("expansion.library", 53L);
	if (ExpansionBase == NULL) {
		SHOWMSG("Cannot open expansopn library!");
		return NULL;
	}

	struct ExpansionIFace *IExpansion = (struct ExpansionIFace *) (IExec->GetInterface((struct Library *) ExpansionBase, "main", 1, NULL));
	if (!IExpansion) {
		SHOWMSG("Cannot obtain expansion interface!");
		IExec->CloseLibrary(ExpansionBase);
		ExpansionBase = NULL;
		return NULL;
	}

    struct Clib4Resource *res = (APTR) IExec->OpenResource(RESOURCE_NAME);
    uint32 pid;
    if (res) {
        /*
         * Check if this process already has a valid _clib4 context.
         * This happens when a .so loaded via dlopen() calls OpenLibrary("clib4.library")
         * a second time.  We must NOT create a new context — that would overwrite pr_UID,
         * orphan the original _clib4 (with its initialised stdio buffers), and cause a
         * crash the next time the main programme calls printf/puts/etc.
         */
        /*
         * The inherited pr_UID of a new child is not ours to read: it is the
         * address of the parent's context, and a parent that has exited in
         * the meantime has freed it. Reading it then gives whatever the
         * memory holds now, or a fault if it is no longer mapped. A process
         * whose own context exists has a node in the resource, so pr_UID is
         * looked at only then.
         */
        struct Process *_me = (struct Process *) IExec->FindTask(NULL);
        if (_me->pr_Task.tc_Node.ln_Type == NT_PROCESS && _me->pr_UID != 0 &&
            processHasNode(res, IDOS->GetPID(0, GPID_PROCESS))) {
            struct _clib4 *existing = (struct _clib4 *) _me->pr_UID;
            /*
             * Only reuse an existing context if it actually belongs to THIS
             * process.  With NP_Child TRUE, a spawned child inherits the
             * parent's pr_UID (pointing to the parent's fully-initialised
             * _clib4).  We must NOT take the early-return for a new child
             * process — it needs its own context so that
             * import_pending_fds_for_process() can run and wire up the
             * inherited file descriptors.
             */
            if (existing->__fully_initialized && existing->self == _me) {
                D(bug("(libOpen) Process already has a valid _clib4 (%p) — reusing it\n", existing));
                existing->__lib_open_count++;
                if (IExpansion != NULL) {
                    IExec->DropInterface((struct Interface *) IExpansion);
                    IExpansion = NULL;
                }
                if (ExpansionBase != NULL) {
                    IExec->CloseLibrary(ExpansionBase);
                    ExpansionBase = NULL;
                }
                return libBase;
            }
        }

        struct Clib4Node c2n;
        pid = IDOS->GetPID(0, GPID_PROCESS);
        uint32 ppid = IDOS->GetPID(0, GPID_PARENT);

        uuid4_generate(c2n.uuid);
        c2n.pid = pid;
        c2n.pPid = ppid;
        c2n.errNo = 0;
        c2n.undo = 0;
        /* Initialize processes hashmap */
        c2n.spawnedProcesses = hashmap_new(sizeof(struct Clib4Children), 0, 0, 0, clib4IntHash, clib4ProcessCompare, NULL, NULL);
        D(bug("(libOpen) c2n.pid = %ld\n", c2n.pid));
        D(bug("(libOpen) c2n.pPid = %ld\n", c2n.pPid));
        D(bug("(libOpen) c2n.uuid = %s\n", c2n.uuid));
        IExec->ObtainSemaphore(&res->mapLock);
        hashmap_set(res->children, &c2n);
        IExec->ReleaseSemaphore(&res->mapLock);

        D(bug("(libOpen) Enabling clib4 optimizations\n"));
#if !defined(__arm__) && !defined(__aarch64__)
        /* PowerPC only: the CPU-family vectors (AltiVec, SPE, 4xx). ARM keeps the generic ones. */
        selectCpuFunctions(IClib4, res);
#ifdef __SPE__
        selectCpuFunctions(ISpeClib4, res);
#endif
#endif

        /* Let's start.. */
        /* If all libraries are opened correctly we can initialize clib4 reent structure */
        D(("Initialize clib4 reent structure"));
        /* Initialize global structure */
        struct _clib4 * __clib4 = (struct _clib4 *) IExec->AllocVecTags(sizeof(struct _clib4),
                                                 AVT_Type, MEMF_SHARED,
                                                 AVT_ClearWithValue, 0,
                                                 TAG_DONE);
        /*
         * A process without a context is not something we can paper over:
         * _main() stores this pointer in pr_UID and every clib4 call reaches
         * the context through it, so carrying on means dereferencing NULL --
         * or, when reent_init() gave up halfway, memory it had already freed.
         * Fail the OpenLibrary() instead and let the startup code report that
         * the library could not be opened.
         */
        if (__clib4 == NULL || !reent_init(__clib4, FALSE)) {
            SHOWMSG("Cannot create the clib4 context; failing the library open");

            if (__clib4 != NULL) {
                IExec->FreeVec(__clib4);
                __clib4 = NULL;
            }

            IExec->ObtainSemaphore(&res->mapLock);
            hashmap_delete(res->children, &c2n);
            IExec->ReleaseSemaphore(&res->mapLock);
            if (c2n.spawnedProcesses != NULL)
                hashmap_free(c2n.spawnedProcesses);

            if (IExpansion != NULL)
                IExec->DropInterface((struct Interface *) IExpansion);
            if (ExpansionBase != NULL)
                IExec->CloseLibrary(ExpansionBase);

            --libBase->libNode.lib_OpenCnt;

            return NULL;
        }

        {
            SHOWMSG("Clib4 allocated and reent initialized");

            char envbuf[ENVBUF + 1];
            char term_buffer[FILENAME_MAX] = {0};
            LONG len;
            struct Process *me = (struct Process *) IExec->FindTask(NULL);

            IUtility->ClearMem(envbuf, ENVBUF + 1);

            __clib4->processId = pid;

            /* Set the current task pointer */
            __clib4->self = me;
            /* Allocate a persistent copy of the uuid.
             * Cannot point into the hashmap because resize invalidates pointers. */
            __clib4->uuid = (char *) IExec->AllocVecTags(UUID4_LEN + 1,
                                                         AVT_Type, MEMF_SHARED,
                                                         AVT_ClearWithValue, 0,
                                                         TAG_DONE);
            if (__clib4->uuid) {
                strncpy(__clib4->uuid, c2n.uuid, UUID4_LEN);
                __clib4->uuid[UUID4_LEN] = '\0';
            }

			/* Get Actual Machine Type */
			IExpansion->GetMachineInfoTags(GMIT_Machine, &__clib4->__machine_type, TAG_DONE);
			D(bug("Using clib4 on machine type %ld", __clib4->__machine_type));
            /* Set _clib4 pointer into process pr_UID
             * This field is copied to any spawned process created by this exe and/or its children
             */
            me->pr_UID = (uint32) __clib4;
            //SetOwnerInfoTags(OI_ProcessInput, 0, OI_OwnerUID, __clib4, TAG_END);

            /* Check if user has choosen a different memory allocator and this needs to be called before
             * clib4_init since stdlib_memory_init will use __wof_mem_allocator_type field
             */
            SHOWMSG("Check for custom memory allocator");
            if ((len = IDOS->GetVar("CLIB4_MEMORY_ALLOCATOR", envbuf, sizeof(envbuf), 0)) >= 0) {
                if (!IUtility->Stricmp(envbuf, "1"))
                    __clib4->__wof_mem_allocator_type = WMEM_ALLOCATOR_SIMPLE;
                else if (!IUtility->Stricmp(envbuf, "2"))
                    __clib4->__wof_mem_allocator_type = WMEM_ALLOCATOR_BLOCK;
                else if (!IUtility->Stricmp(envbuf, "3"))
                    __clib4->__wof_mem_allocator_type = WMEM_ALLOCATOR_STRICT;
                else if (!IUtility->Stricmp(envbuf, "4"))
                    __clib4->__wof_mem_allocator_type = WMEM_ALLOCATOR_BLOCK_FAST;
                else if (!IUtility->Stricmp(envbuf, "5"))
                    __clib4->__wof_mem_allocator_type = WMEM_ALLOCATOR_GUARD;
                else if (!IUtility->Stricmp(envbuf, "6"))
                    __clib4->__wof_mem_allocator_type = WMEM_ALLOCATOR_GUARD_BEFORE;
                // else leave the default one
            }

            /* After reent structure we can initialize clib4 subsystems */
            SHOWMSG("Calling clib4 init functions");
            clib4_init();
            SHOWMSG("Done. All init functions called");

            /* Import any file descriptors inherited from the parent process.
             * Must be done AFTER clib4_init (which runs stdio_file_init and
             * sets up __fd[0..2]) so that __clib4 is the child's own context. */
            {
                extern void import_pending_fds_for_process(struct _clib4 *__clib4, uint32 pid, uint32 ppid);
                import_pending_fds_for_process(__clib4, pid, ppid);
            }

            /* Copy environment variables into clib4 reent structure */
            SHOWMSG("Make environment");
			makeEnvironment(__clib4);
            if (!__clib4->__environment) {
                __clib4->__environment = empty_env;
                __clib4->__environment_allocated = FALSE;
            }
            else
                __clib4->__environment_allocated = TRUE;

            SHOWMSG("Check for custom TERM");
            /* Set default terminal mode to "amiga-clib4" if not set.
               It is safe to call setenv() since constructors are called
            */
            char *terminal = getenv("TERM");
            if (terminal == NULL) {
                IUtility->Strlcpy(term_buffer, "amiga-clib4", FILENAME_MAX);
                setenv("TERM", term_buffer, true);
            }

            /* The following code will be executed if the program is to keep
               running in the shell or was launched from Workbench. */
            __clib4->__old_priority = me->pr_Task.tc_Node.ln_Pri;

            /* Change the task priority, if requested. */
            if (-128 <= __clib4->__priority && __clib4->__priority <= 127)
                IExec->SetTaskPri((struct Task *) me, __clib4->__priority);

            /* Set __current_path_name to a valid value */
            UBYTE current_dir_name[256] = {0};
            if (IDOS->NameFromLock(me->pr_CurrentDir, (STRPTR) current_dir_name, sizeof(current_dir_name))) {
                __set_current_path((const char *) current_dir_name);
            }

            ITimer->GetSysTime((struct TimeVal *) &__clib4->clock);

            /* Try to find external CTOR/DTOR lists from the executable
             * This is needed for -nostartfiles executables with C++ code
             */
            SHOWMSG("Looking for external destructors");
            find_external_ctors_dtors(__clib4);

            /* Count the main task's CPU time (clock(), getrusage()) */
            __cpu_clock_start(&__clib4->__cpu_main);
            __sampler_start(__clib4);

            /* From here on all allocations are the program's */
            __leak_check_start(__clib4);

            /* At this point exe is fully initialized */
            __clib4->__fully_initialized = TRUE;
            __clib4->__lib_open_count = 1;
#ifdef ARIAOS4
            __reap_program_add(__clib4);
#endif
            SHOWMSG("Library initialized");
        }
    }
	if (IExpansion != NULL) {
  		IExec->DropInterface((struct Interface *) IExpansion);
  		IExpansion = NULL;
  	}

	if (ExpansionBase != NULL) {
		IExec->CloseLibrary(ExpansionBase);
		ExpansionBase = NULL;
	}

    return libBase;
}

/* What a program still has attached goes, with the keymap locked by the caller. */
void __shm_detach_all(struct Clib4Resource *res, struct _clib4 *__clib4) {
    for (int s = 0; s < __SHM_TRACKING_MAX; s++) {
        if (__clib4->__shm_tracking[s].id >= 0) {
            struct shmid_ds *si = GetIPCById(&res->shmcx.keymap,
                                             __clib4->__shm_tracking[s].id);
            if (si) {
                si->shm_nattach--;
                if (si->shm_nattach == 0 && (si->flags & SHMFLG_DeleteMe)) {
                    res->shmcx.totshm -= si->shm_segsz;
                    /* Destroy inline — shm_destroy is static in sysv_shmget.c */
                    if (si->shm_amp) {
                        IExec->FreeVec(si->shm_amp);
                    }
                    IExec->FreeVec(si);
                    res->shmcx.keymap.objv[__clib4->__shm_tracking[s].id] = 0;
                    res->shmcx.keymap.nused--;
                }
            }
            __clib4->__shm_tracking[s].id = -1;
            __clib4->__shm_tracking[s].addr = NULL;
        }
    }
    __clib4->__shm_tracking_count = 0;
}

BPTR libExpunge(struct LibraryManagerInterface *Self) {
    BPTR result = 0;
    struct Clib4Library *libBase = (struct Clib4Library *) Self->Data.LibBase;

    /* Still open: only mark the library for expunge at its last close.
     * This has to come before anything is torn down. ramlib asks every
     * library to expunge when memory runs short, whoever has it open, and
     * the resource below is what libOpen() and libClose() find each
     * process' context through: freed under running programs, a close skips
     * its process' teardown and the next open makes no context at all.
     * On ARiAOS4 the reaper must also stop first (__reap_stop()): while it
     * cannot, programs still use the resource and all of it stays. */
#ifdef ARIAOS4
    if (libBase->libNode.lib_OpenCnt || !__reap_stop()) {
#else
    if (libBase->libNode.lib_OpenCnt) {
#endif
        libBase->libNode.lib_Flags |= LIBF_DELEXP;
        return result;
    }

    __group_lists_exit();

    struct Clib4Resource *res = (APTR) IExec->OpenResource(RESOURCE_NAME);
    if (res) {
        IExec->ObtainSemaphore(&res->semaphore);
        if (res->__wmem_allocator != NULL) {
            wmem_destroy_allocator((wmem_allocator_t *) res->__wmem_allocator);
            res->__wmem_allocator = NULL;
        }
        IExec->ReleaseSemaphore(&res->semaphore);

        IPCMapUninit(&res->shmcx.keymap);
        IPCMapUninit(&res->msgcx.keymap);
        IPCMapUninit(&res->semcx.keymap);
        hashmap_free(res->uxSocketsMap);

        size_t iter = 0;
        void *item;
        while (hashmap_iter(res->children, &iter, &item)) {
            const struct Clib4Node *node = item;
            if (node->undo)
                IExec->FreeVec(node->undo);
            /* Nodes left behind by processes that never ran libClose
             * (e.g. crashed) still own their spawnedProcesses hashmap
             * and possibly fd-inherit specs never consumed by children. */
            if (node->spawnedProcesses) {
                size_t child_iter = 0;
                void *child_item;
                while (hashmap_iter(node->spawnedProcesses, &child_iter, &child_item)) {
                    struct Clib4Children *child = child_item;
                    if (child->fdInherit != NULL) {
                        IExec->FreeVec(child->fdInherit);
                        child->fdInherit = NULL;
                    }
                }
                hashmap_free(node->spawnedProcesses);
            }
        }

        hashmap_free(res->children);
        if (res->fallbackClib) {
            reent_exit(res->fallbackClib);
            /* reent_exit() releases the contents but not the structure
             * itself, which was allocated with AllocVecTags in libInit. */
            IExec->FreeVec(res->fallbackClib);
            res->fallbackClib = NULL;
        }

        IExec->RemResource(res);
        IExec->FreeVec(res);
    }

    closeLibraries();

    IExec->Remove(&libBase->libNode.lib_Node);
    result = libBase->SegList;
    IExec->DeleteLibrary(&libBase->libNode);

    return result;
}

BPTR libClose(struct LibraryManagerInterface *Self) {
    struct Clib4Library *libBase = (struct Clib4Library *) Self->Data.LibBase;
    struct Clib4Resource *res = (APTR) IExec->OpenResource(RESOURCE_NAME);
    if (res) {
        uint32 pid = IDOS->GetPID(0, GPID_PROCESS);
        size_t iter = 0;
        struct Process *me = (struct Process *) IExec->FindTask(NULL);
        void *item;

        struct _clib4 * __clib4 = NULL;

        if (me->pr_Task.tc_Node.ln_Type == NT_PROCESS)
            __clib4 = (struct _clib4 *) me->pr_UID;

        /*
         * Closed by a task that has no context of its own to end: it never
         * opened the library (a library that opened clib4.library in its init,
         * on the loader's process, may be expunged by another one), or pr_UID
         * is only its parent's, whose last reference is not the child's to
         * give up. The context belongs to the process that opened it and only
         * that process can end it, so nothing is torn down here and the
         * reference stays counted: with it gone the library could be expunged
         * while that process still has its context.
         */
        if (__clib4 == NULL || !__clib4->__fully_initialized ||
            (__clib4->self != me && __clib4->__lib_open_count <= 1)) {
            D(bug("(libClose) Closed by a task that did not open it, reference kept\n"));
            return 0;
        }

        struct Task *t = IExec->FindTask(NULL);
        D(("[__getclib4 :] ln_Type == %ld, pr_UID == %ld\n", t->tc_Node.ln_Type, ((struct Process *)t)->pr_UID));

        /*
         * If the per-process open count is > 1, this is a secondary close
         * (e.g. libc.so being unloaded via dlclose while the main programme is
         * still running).  Just decrement the count and skip the teardown.
         */
        if (__clib4->__lib_open_count > 1) {
            D(bug("(libClose) Secondary close — open_count %d -> %d, skipping teardown\n",
                  __clib4->__lib_open_count, __clib4->__lib_open_count - 1));
            __clib4->__lib_open_count--;
            --libBase->libNode.lib_OpenCnt;
            return 0;
        }
        __clib4->__lib_open_count = 0;

#ifdef ARIAOS4
        /* Closed from outside from here on, it is left to dos alone: this context is about to go. */
        __reap_program_remove(__clib4);
#endif

        /* Call external destructors only for -nostartfiles executables.
         * For normal executables, call_main() already calls _end_ctors(__EXT_DTOR_LIST__).
         */
        if (!__clib4->__call_main_executed && __clib4->__external_dtors != NULL && !__clib4->__external_dtors_called) {
            SHOWMSG("Calling external dtors (auto-discovered from -nostartfiles exe)");
            _end_ctors(__clib4->__external_dtors);
            __clib4->__external_dtors_called = TRUE;
            SHOWMSG("Done. All external destructors called");
        }

        /* Close the RANDOM: streams getrandom() keeps open. This has to happen
         * before clib4_exit(), which tears the file descriptor table down. */
        if (__clib4->randfd[0] >= 0) {
            SHOWMSG("Closing randfd[0]");
            close(__clib4->randfd[0]);
            __clib4->randfd[0] = -1;
        }

        if (__clib4->randfd[1] >= 0) {
            SHOWMSG("Closing randfd[1]");
            close(__clib4->randfd[1]);
            __clib4->randfd[1] = -1;
        }

        __sampler_end(__clib4);
        __leak_check_files(__clib4);

        /* Always call clib4 internal cleanup functions, in the reverse
         * order of clib4_init(). These include stdlib_memory_exit (frees
         * per-process memory mutex), stdio_exit, __pthread_exit, etc.
         * call_main() only handles __EXT_DTOR_LIST__ (the exe's own dtors),
         * not the library's internal cleanup. */
        SHOWMSG("Calling clib4 exit functions");
        clib4_exit();
        SHOWMSG("Done. All clib4 exit functions called");

#ifdef ARIAOS4
        /* Its threads are done with: the task is in no thread group, and the shell that ran it is no thread of it. */
        __reap_threads_done();
#endif

        /* Now safe to restore task priority and deallocate resources */
        /* Restore the task priority. */
        IExec->SetTaskPri((struct Task *) me, __clib4->__old_priority);

        /* Free environment memory */
        if (__clib4->__environment_allocated) {
            SHOWMSG("Clearing Environment");
            freeEnvironment(__clib4);
        }

        /* Auto-detach any SHM segments this process left attached.
         * This prevents dangling nattach counts in the global keymap
         * when a process crashes or forgets to call shmdt(). */
        if (__clib4->__shm_tracking_count > 0) {
            SHOWMSG("Auto-detaching orphaned SHM segments");
            IPCLock(&res->shmcx.keymap);
            __shm_detach_all(res, __clib4);
            IPCUnlock(&res->shmcx.keymap);
        }

        /* The count's hooks use __clib4 through pr_UID: they stop first */
        __cpu_clock_stop(&__clib4->__cpu_main);

        SHOWMSG("Calling reent_exit on _clib4");
        __clib4->__fully_initialized = FALSE;
        reent_exit(__clib4);
        SHOWMSG("Done");

        IExec->ObtainSemaphore(&res->mapLock);
        while (hashmap_iter(res->children, &iter, &item)) {
            const struct Clib4Node *node = item;
            if (node->pid == pid) {
                /* Remove spawnedProcess hashmap */
                if (node->spawnedProcesses != NULL) {
                    /* Free any fd-inherit spec that was never consumed by
                     * its child (AllocVecTags'd in build_fd_inherit_spec). */
                    size_t child_iter = 0;
                    void *child_item;
                    while (hashmap_iter(node->spawnedProcesses, &child_iter, &child_item)) {
                        struct Clib4Children *child = child_item;
                        if (child->fdInherit != NULL) {
                            IExec->FreeVec(child->fdInherit);
                            child->fdInherit = NULL;
                        }
                    }
                    hashmap_free(node->spawnedProcesses);
                }
                if (node->undo)
                    IExec->FreeVec(node->undo);
                hashmap_delete(res->children, node);
                break;
            }
        }
        IExec->ReleaseSemaphore(&res->mapLock);

        __leak_check_end(__clib4);

        /*
         * Destroy this process' wmem allocator. Everything the program
         * obtained through malloc() and never freed is returned to the
         * system here, at process exit, instead of accumulating in the
         * old system-wide allocator singleton until the last clib4
         * process terminated. In DEBUG builds this also prints the
         * memory accounting report on the serial port.
         */
        if (__clib4->__wmem_allocator != NULL) {
            wmem_destroy_allocator((wmem_allocator_t *) __clib4->__wmem_allocator);
            __clib4->__wmem_allocator = NULL;
        }

        /*
         * Clear pr_UID and free the _clib4 struct so the next process
         * (or re-run from the same shell) does not find a stale pointer.
         * Without this, the next libOpen() would see __fully_initialized
         * still TRUE in freed memory and skip creating a new context.
         */
        me->pr_UID = 0;
        if (__clib4->uuid) {
            IExec->FreeVec(__clib4->uuid);
            __clib4->uuid = NULL;
        }
        IExec->FreeVec(__clib4);
    }

    --libBase->libNode.lib_OpenCnt;

    if (libBase->libNode.lib_OpenCnt) {
        return 0;
    }

    /* Last process closed the library. The allocator is per-process now
     * and was already destroyed above; res->__wmem_allocator is only ever
     * populated by old statically linked binaries whose embedded
     * stdlib_memory_init still creates the legacy system-wide singleton.
     * Destroy it here instead of waiting for libExpunge, which only runs
     * if the system flushes the library from memory. */
    if (res) {
        IExec->ObtainSemaphore(&res->semaphore);
        if (libBase->libNode.lib_OpenCnt == 0 && res->__wmem_allocator != NULL) {
            wmem_destroy_allocator((wmem_allocator_t *) res->__wmem_allocator);
            res->__wmem_allocator = NULL;
        }
        IExec->ReleaseSemaphore(&res->semaphore);
    }

    if (libBase->libNode.lib_Flags & LIBF_DELEXP) {
        return (BPTR) Self->LibExpunge();
    } else {
        return 0;
    }
}

uint32 clib4Obtain(struct Clib4IFace *Self) {
    return ++Self->Data.RefCount;
}

uint32 clib4Release(struct Clib4IFace *Self) {
    return --Self->Data.RefCount;
}

/* ------------------- Manager Interface ------------------------ */
/* These are generic. Replace if you need more fancy stuff */
static uint32 _manager_Obtain(struct LibraryManagerInterface *Self) {
    uint32 res;
#if defined(__arm__) || defined(__aarch64__)
    /* ARM: the compiler's atomic (ldrex/strex); the PowerPC lwarx loop is below */
    res = __atomic_add_fetch(&Self->Data.RefCount, 1, __ATOMIC_SEQ_CST);
#else
    __asm__ __volatile__(
            "1:	lwarx	%0,0,%1\n"
            "addic	%0,%0,1\n"
            "stwcx.	%0,0,%1\n"
            "bne-	1b"
            : "=&r" (res)
            : "r" (&Self->Data.RefCount)
            : "cc", "memory");
#endif

    return res;
}

static uint32 _manager_Release(struct LibraryManagerInterface *Self) {
    uint32 res;
#if defined(__arm__) || defined(__aarch64__)
    res = __atomic_sub_fetch(&Self->Data.RefCount, 1, __ATOMIC_SEQ_CST);
#else
    __asm__ __volatile__(
            "1:	lwarx	%0,0,%1\n"
            "addic	%0,%0,-1\n"
            "stwcx.	%0,0,%1\n"
            "bne-	1b"
            : "=&r" (res)
            : "r" (&Self->Data.RefCount)
            : "cc", "memory");
#endif

    return res;
}


int libReserved(void) {
    __CLIB4->_errno = ENOSYS;
    return -1;
}

uint64_t
unixSocketHash(const void *item, uint64_t seed0, uint64_t seed1) {
    const struct UnixSocket *unixSocket = item;
    return hashmap_xxhash3(unixSocket->name, strlen(unixSocket->name), seed0, seed1);
}

int
unixSocketCompare(const void *a, const void *b, void *udata) {
    const struct UnixSocket *ua = a;
    const struct UnixSocket *ub = b;
    return strcmp(ua->name, ub->name);
}

uint64_t
clib4IntHash(const void *item, uint64_t seed0, uint64_t seed1) {
    return hashmap_xxhash3(item, sizeof(int), seed0, seed1);
}


uint64_t
clib4NodeHash(const void *item, uint64_t seed0, uint64_t seed1) {
    const struct Clib4Node *node = item;
    return hashmap_xxhash3(node->uuid, strlen(node->uuid), seed0, seed1);
}

int
clib4NodeCompare(const void *a, const void *b, void *udata) {
    const struct Clib4Node *ua = a;
    const struct Clib4Node *ub = b;
    return strcmp(ua->uuid, ub->uuid);
}

int
clib4ProcessCompare(const void *a, const void *b, void *udata) {
    const struct Clib4Children *ua = a;
    const struct Clib4Children *ub = b;
    return ua->pid - ub->pid;
}

struct Clib4Library *libInit(struct Clib4Library *libBase, BPTR seglist, struct ExecIFace *const iexec) {
    libBase->libNode.lib_Node.ln_Type = NT_LIBRARY;
    libBase->libNode.lib_Node.ln_Pri = LIBPRI;
    libBase->libNode.lib_Node.ln_Name = (char *)LIBNAME;
    libBase->libNode.lib_Flags = LIBF_SUMUSED | LIBF_CHANGED;
    libBase->libNode.lib_Version = VERSION;
    libBase->libNode.lib_Revision = REVISION;
    libBase->libNode.lib_IdString = (char *)VSTRING;
    libBase->SegList = seglist;

    SysBase = (struct ExecBase *) iexec->Data.LibBase;
    IExec = iexec;

    /* Open libraries */
    DOSBase = IExec->OpenLibrary("dos.library", MIN_OS_VERSION);
    if (DOSBase) {
        IDOS = (struct DOSIFace *) IExec->GetInterface((struct Library *) DOSBase, "main", 1, NULL);
        if (!IDOS) {
            goto out;
        }
    } else
        goto out;

    TimeReq = openTimer(UNIT_MICROHZ);
    if (!TimeReq) {
        goto out;
    }

    struct Device *TimerBase = TimeReq->Request.io_Device;
    ITimer = (struct TimerIFace *) IExec->GetInterface((struct Library *) TimerBase, "main", 1, NULL);
    if (!ITimer) {
        goto out;
    }

    struct Library *__ElfBase = IExec->OpenLibrary("elf.library", MIN_OS_VERSION);
    if (__ElfBase) {
        if (__ElfBase->lib_Version == 52 && __ElfBase->lib_Revision == 1) { // .so stuff doesn't work with pre-52.2
            goto out;
        }

        __IElf = (struct ElfIFace *) IExec->GetInterface(__ElfBase, "main", 1, NULL);
        if (!__IElf) {
            goto out;
        }
    } else {
        goto out;
    }

    __UtilityBase = IExec->OpenLibrary("utility.library", MIN_OS_VERSION);
    if (__UtilityBase) {
        __IUtility = (struct UtilityIFace *) IExec->GetInterface(__UtilityBase, "main", 1, NULL);
        if (__IUtility == NULL) {
            goto out;
        }
    } else {
        goto out;
    }

    /* Open resource */
    struct Clib4Resource *res = (APTR) iexec->OpenResource(RESOURCE_NAME);
    if (!res) {
        res = iexec->AllocVecTags(
                sizeof(struct Clib4Resource),
                AVT_Type, MEMF_SHARED,
                AVT_ClearWithValue, 0,
                AVT_Lock, TRUE,
                TAG_END);

        if (res) {
            res->resource.lib_Version = VERSION;
            res->resource.lib_Revision = REVISION;
            res->resource.lib_IdString = (STRPTR) RESOURCE_NAME;
            res->resource.lib_Node.ln_Name = (STRPTR) RESOURCE_NAME;
            res->resource.lib_Node.ln_Type = NT_RESOURCE;

            iexec->InitSemaphore(&res->semaphore);
            iexec->InitSemaphore(&res->mapLock);
            iexec->InitSemaphore(&res->appendLock);
            res->debugLevel = getDebugLevel(SysBase);
            D(bug("(libInit) Current Exec debug level: %ld\n", res->debugLevel));
            /* Initialize clib4 children hashmap */
            res->children = hashmap_new(sizeof(struct Clib4Node), 0, 0, 0, clib4NodeHash, clib4NodeCompare, NULL, NULL);
            /* Initialize unix sockets hashmap */
            res->uxSocketsMap = hashmap_new(sizeof(struct UnixSocket), 0, 0, 0, unixSocketHash, unixSocketCompare, NULL, NULL);

            /* Initialize fallback clib4 reent structure */
            res->fallbackClib = (struct _clib4 *) iexec->AllocVecTags(sizeof(struct _clib4),
                                                                      AVT_Type, MEMF_SHARED,
                                                                      AVT_ClearWithValue, 0,
                                                                      TAG_DONE);
            /* The result was never looked at here: a failed allocation, or a
             * reent_init() that gave up halfway, left every later access
             * going through a NULL or an already freed pointer. */
            if (res->fallbackClib == NULL || !reent_init(res->fallbackClib, TRUE)) {
                SHOWMSG("Cannot create the fallback clib4 context");

                if (res->fallbackClib != NULL) {
                    iexec->FreeVec(res->fallbackClib);
                    res->fallbackClib = NULL;
                }
                hashmap_free(res->children);
                hashmap_free(res->uxSocketsMap);
                iexec->FreeVec(res);
                res = NULL;

                goto out;
            }
            res->fallbackClib->self = (struct Process *) IExec->FindTask(NULL);
            res->fallbackClib->__check_abort_enabled = TRUE;
            res->fallbackClib->__fully_initialized = TRUE;
            ITimer->GetSysTime((struct TimeVal *) &res->fallbackClib->clock);

            /* Init SYSV structures */
            IPCMapInit(&res->shmcx.keymap);
            res->shmcx.totshm = 0;
            res->shmcx.shmmax = DEF_SHMMAX;
            res->msgcx.qsizemax = DEF_QSIZEMAX;
            IPCMapInit(&res->msgcx.keymap);
            IPCMapInit(&res->semcx.keymap);

            IExec->GetCPUInfoTags(
                    GCIT_VectorUnit, &res->altivec,
                    GCIT_Family, &res->cpufamily,
                    TAG_DONE);

            res->size = sizeof(*res);
            iexec->AddResource(res);
        } else {
            goto out;
        }
    }

    __group_lists_init();

#ifdef ARIAOS4
    __reap_init();
#endif

    Clib4Base = libBase;

    return libBase;

out:
    /* if we jump in out we need to close all libraries and return NULL */
    closeLibraries();

    return NULL;
}

static void *libManagerVectors[] = {
        (void *) _manager_Obtain,
        (void *) _manager_Release,
        (void *) 0,
        (void *) 0,
        (void *) libOpen,
        (void *) libClose,
        (void *) libExpunge,
        (void *) 0,
        (void *) (APTR) - 1,
};

static struct TagItem libManagerTags[] = {
        {MIT_Name,        (uint32) "__library"},
        {MIT_VectorTable, (uint32) libManagerVectors},
        {MIT_Version,     1},
        {MIT_DataSize,    0},
        {TAG_DONE,        0}
};

extern struct _clib4 *__getClib4(void);

#ifdef __SPE__
/*
 * The SPE library has two interfaces: "main", for classic programs, with
 * classic ABI entry points for the functions that need them, and "spe",
 * for SPE programs (see classic_abi.h).
 */
#include "classic_abi_entries.h"

#define CLIB4_VECTORS clib4Vectors
#define CLASSIC_ABI(function) (__classic_##function)
#include "clib4_vectors.h"
#undef CLIB4_VECTORS
#undef CLASSIC_ABI

#define CLIB4_VECTORS clib4SpeVectors
#define CLASSIC_ABI(function) (function)
#include "clib4_vectors.h"
#undef CLIB4_VECTORS
#undef CLASSIC_ABI

static struct TagItem speTags[] = {
        {MIT_Name,        (uint32) "spe"},
        {MIT_VectorTable, (uint32) clib4SpeVectors},
        {MIT_Version,     1},
        {MIT_DataSize,    0},
        {TAG_DONE,        0}
};
#else
#define CLIB4_VECTORS clib4Vectors
#define CLASSIC_ABI(function) (function)
#include "clib4_vectors.h"
#undef CLIB4_VECTORS
#undef CLASSIC_ABI
#endif

static struct TagItem mainTags[] = {
        {MIT_Name,        (uint32) "main"},
        {MIT_VectorTable, (uint32) clib4Vectors},
        {MIT_Version,     1},
        {MIT_DataSize,    0},
        {TAG_DONE,        0}
};

/* MLT_INTERFACES array */
static uint32 libInterfaces[] = {
        (uint32) libManagerTags,
        (uint32) mainTags,
#ifdef __SPE__
        (uint32) speTags,
#endif
        0
};

/* CreateLibrary tag list */
static struct TagItem libCreateTags[] = {
        {CLT_DataSize,   (uint32)(sizeof(struct Clib4Library))},
        {CLT_Interfaces, (uint32) libInterfaces},
        {CLT_InitFunc,   (uint32) libInit},
        {TAG_DONE,       0}
};

const struct Resident __attribute__((used)) RomTag = {
        RTC_MATCHWORD,
        (struct Resident *) &RomTag,
        (struct Resident *) &RomTag + 1,
        RTF_NATIVE | RTF_AUTOINIT,
        VERSION,
        NT_LIBRARY,
        LIBPRI, /* PRI, usually not needed unless you're resident */
        LIBNAME,
        VSTRING,
        (APTR) libCreateTags
};

int
library_start(char *argstr,
              int arglen,
              int (*start_main)(int, char **, char **),
              void (*__EXT_CTOR_LIST__[])(void),
              void (*__EXT_DTOR_LIST__[])(void),
              struct WBStartup *sms) {

    int result = _main(argstr, arglen, start_main, __EXT_CTOR_LIST__, __EXT_DTOR_LIST__, sms);

    return result;
}

/************** STATIC FUNCTIONS ***********************/
static int32 getDebugLevel(struct ExecBase *sysbase) {
    struct ExecIFace *iexec = (APTR) sysbase->MainInterface;
    int32  debugLevel = 0;

    struct DebugIFace *idebug = (struct DebugIFace *) iexec->GetInterface(&sysbase->LibNode, "debug", 1, NULL);

    if (idebug) {
        debugLevel = idebug->GetDebugLevel();
        iexec->DropInterface((struct Interface *) idebug);
    }
    return debugLevel;
}

static struct TimeRequest *openTimer(uint32 unit) {
    struct MsgPort *mp;
    struct TimeRequest *tr;

    mp = IExec->AllocSysObjectTags(ASOT_PORT,
                                   ASOPORT_AllocSig, FALSE,
                                   ASOPORT_Signal, SIGB_SINGLE,
                                   TAG_END);

    tr = IExec->AllocSysObjectTags(ASOT_IOREQUEST,
                                   ASOIOR_ReplyPort, mp,
                                   ASOIOR_Size, sizeof(struct TimeRequest),
                                   TAG_END);

    if (tr == NULL) {
        IExec->FreeSysObject(ASOT_PORT, mp);
        return NULL;
    }

    if (IExec->OpenDevice(TIMERNAME, unit, (struct IORequest *) tr, 0) != 0) {
        IExec->FreeSysObject(ASOT_IOREQUEST, tr);
        IExec->FreeSysObject(ASOT_PORT, mp);
        return NULL;
    }

    return tr;
}

static void closeTimer(struct TimeRequest *tr) {
    if (tr != NULL) {
        struct MsgPort *mp = tr->Request.io_Message.mn_ReplyPort;

        IExec->CloseDevice((struct IORequest *) tr);

        IExec->FreeSysObject(ASOT_IOREQUEST, tr);
        IExec->FreeSysObject(ASOT_PORT, mp);
    }
}