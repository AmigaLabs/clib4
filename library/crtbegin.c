/*
 * $Id: crtbegin.c,v 1.4 2026-03-11 21:07:25 clib4devs Exp $
 */

#undef __USE_INLINE__
#define __NOLIBBASE__
#define __NOGLOBALIFACE__

#ifndef EXEC_TYPES_H
#include <exec/types.h>
#endif /* EXEC_TYPES_H */

#include <stdint.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/utility.h>

#include <workbench/startup.h>

#include "shared_library/interface.h"

#include "c.lib_rev.h"

#ifndef _DEBUG_H
#include "debug/debug.h"
#endif /* _DEBUG_H */

/*
 * Dummy constructor and destructor array. The linker script will put these at the
 * very beginning of section ".ctors" and ".dtors". crtend.o contains a similar entry
 * with a NULL pointer entry and is put at the end of the sections. This way, the init
 * code can find the global constructor/destructor pointers.
 *
 * WARNING:
 * This hack does not work correctly with GCC 5 and higher. The optimizer
 * will see a one element array and act appropriately. The current workaround
 * is to use -fno-aggressive-loop-optimizations when compiling this file.
 *
 * NOTE:  In order to be able to support SVR4 shared libraries, we arrange
 * to have one set of symbols { __CTOR_LIST__, __DTOR_LIST__, __CTOR_END__,
 * __DTOR_END__ } per root executable and also one set of these symbols
 * per shared library.  So in any given whole process image, we may have
 * multiple definitions of each of these symbols.  In order to prevent
 * these definitions from conflicting with one another, and in order to
 * ensure that the proper lists are used for the initialization/finalization
 * of each individual shared library (respectively), we give these symbols
 * only internal (i.e. `static') linkage, and we also make it a point to
 * refer to only the __CTOR_END__ symbol in sh/crtend.o and the __DTOR_LIST__
 * symbol in sh/crtbegin.o, where they are defined.  */

#ifdef __SPE__
/*
 * .ctors is the first section of a program's writable segment, and the loader places
 * that segment by its start. On a multiple of 8, the doubles in .data and .bss
 * stay on the 8 byte boundaries the linker gave them, which SPE's evldd and
 * evstdd need: an alignment exception is not emulated.
 */
static void (*__CTOR_LIST__[1])(void) __attribute__((section(".ctors"), aligned(8))) = { (void *)~0 };
#else
static void (*__CTOR_LIST__[1])(void) __attribute__((section(".ctors"))) = { (void *)~0 };
#endif
static void (*__DTOR_LIST__[1])(void) __attribute__((section(".dtors"))) = { (void *)~0 };

/* ===== BEGIN EH FRAME SUPPORT ===== */

/* Object structure for exception handling frame registration */
struct object {
    void *pc_begin;
    void *tbase;
    void *dbase;
    union {
        const void *single;
        struct dwarf_fde *array;
    } u;
    union {
        struct {
            unsigned long sorted : 1;
            unsigned long from_array : 1;
            unsigned long mixed_encoding : 1;
            unsigned long encoding : 8;
            unsigned long count : 21;
        } b;
        size_t i;
    } s;
    struct object *next;
};

/* Mark the beginning of the exception handling frames */
static const char __EH_FRAME_BEGIN__[] __attribute__((used, section(".eh_frame"), aligned(4))) = { };

/* Weak declarations for the frame registration functions from libgcc */
extern void __register_frame_info(const void *, struct object *) __attribute__((weak));
extern void *__deregister_frame_info(const void *) __attribute__((weak));

/* Storage for the object that describes this compilation unit's frames */
static struct object frame_object;

/* Register exception handling frame information */
static void
__register_frame_info_clib4(void) {
    /* Verify that __register_frame_info is actually available and points to valid code */
    if (__register_frame_info && (uintptr_t)__register_frame_info > 0x1000) {
        __register_frame_info(__EH_FRAME_BEGIN__, &frame_object);
    }
}

/* Deregister exception handling frame information */
static void
__deregister_frame_info_clib4(void) {
    /* Verify that __deregister_frame_info is actually available and points to valid code */
    if (__deregister_frame_info && (uintptr_t)__deregister_frame_info > 0x1000) {
        __deregister_frame_info(__EH_FRAME_BEGIN__);
    }
}

/* ===== END EH FRAME SUPPORT ===== */

const struct Library *SysBase = NULL;
const struct ExecIFace *IExec = NULL;

const struct Library *DOSBase = NULL;
const struct DOSIFace *IDOS = NULL;

const struct Library *UtilityBase = NULL;
const struct UtilityIFace *IUtility = NULL;

struct Library *ElfBase = NULL;
struct ElfIFace *IElf = NULL;

const struct Clib4IFace *IClib4 = NULL;

register void *r13 __asm("r13");
extern void *_SDA_BASE_ __attribute__((force_no_baserel));

#ifdef CLIB4_MBASEREL
extern void *_DATA_BASE_ __attribute__((force_no_baserel));
register void *r2 __asm("r2");
#endif

extern int main(int, char **, char **);
int clib4_start(char *args, const int32 arglen, struct Library *sysbase);
int _start(char *argstring, int32 arglen, struct Library *sysbase);

/*
 * The SPE clib4.library has the functions for SPE programs in its "spe"
 * interface; "main" has classic ABI entry points for classic programs.
 */
#ifdef __SPE__
#define CLIB4_INTERFACE "spe"
#else
#define CLIB4_INTERFACE "main"
#endif

static struct Interface *OpenLibraryInterface(struct ExecIFace *iexec, const char *name, int version, const char *interface_name) {
    struct Library *library;
    struct Interface *interface;

    library = iexec->OpenLibrary(name, version);
    if (library == NULL)
        return NULL;

    interface = iexec->GetInterface(library, interface_name, 1, NULL);
    if (interface == NULL) {
        iexec->CloseLibrary(library);
        return NULL;
    }

    return interface;
}

static void CloseLibraryInterface(struct ExecIFace *iexec, struct Interface *interface) {
    if (interface != NULL) {
        struct Library *library = interface->Data.LibBase;

        iexec->DropInterface(interface);
        interface = NULL;
        if (library != NULL) {
            iexec->CloseLibrary(library);
            library = NULL;
        }
    }
}

int
clib4_start(char *args, const int32 arglen, struct Library *sysbase) {
    struct ExecIFace *iexec;
    struct Clib4IFace *iclib4 = NULL;
    struct DOSIFace *idos;

    int rc = -1;
    void *old_r13 = r13;

    struct Process *me;
    struct WBStartup *sms = NULL;

    r13 = &_SDA_BASE_;
    SysBase = sysbase;

    /* Register exception handling frames EARLY, before any C++ code runs */
    __register_frame_info_clib4();

    iexec = (struct ExecIFace *) ((struct ExecBase *) SysBase)->MainInterface;
    iexec->Obtain();

    /* Pick up the Workbench startup message, if available. */
    me = (struct Process *) iexec->FindTask(NULL);
    if (!me->pr_CLI) {
        struct MsgPort *mp = &me->pr_MsgPort;
        iexec->WaitPort(mp);
        sms = (struct WBStartup *) iexec->GetMsg(mp);
    }

    IExec = iexec;
    idos = (struct DOSIFace *) OpenLibraryInterface(iexec, "dos.library", MIN_OS_VERSION, "main");
    if (idos) {
        IDOS = idos;
        IUtility = (struct UtilityIFace *) OpenLibraryInterface(iexec, "utility.library", MIN_OS_VERSION, "main");
        if (IUtility != NULL) {
            UtilityBase = IUtility->Data.LibBase;
            iclib4 = (struct Clib4IFace *) OpenLibraryInterface(iexec, "clib4.library", 1, CLIB4_INTERFACE);
            if (iclib4 != NULL) {
                const struct Library *clib4base = ((struct Interface *) iclib4)->Data.LibBase;
                if (clib4base->lib_Version > VERSION || (clib4base->lib_Version == VERSION && clib4base->lib_Revision >= REVISION)) {
                    IClib4 = iclib4;

                    rc = iclib4->library_start(args, arglen, main, __CTOR_LIST__, __DTOR_LIST__, sms);
                }
                else {
                    idos->Printf("This program requires clib4.library version %ld.%ld\n", VERSION, REVISION);
                }
            } else {
                idos->Printf("Cannot open %s\n", VERS);
            }
        }
        else {
            idos->Printf("Cannot open utility.library version %ld!\n", MIN_OS_VERSION);
        }
    }
    else {
        iexec->Alert(AT_Recovery | AG_OpenLib | AO_DOSLib);
    }

    /* Deregister EH frames before cleanup */
    __deregister_frame_info_clib4();

    CloseLibraryInterface(iexec, (struct Interface *) iclib4);
    CloseLibraryInterface(iexec, (struct Interface *) IUtility);
    CloseLibraryInterface(iexec, (struct Interface *) idos);

    iexec->Release();

    r13 = old_r13;

    return rc;
}

int
_start(STRPTR argstring, int32 arglen, struct Library *sysbase) {

#ifdef CLIB4_MBASEREL
    void *old_r2 = r2;
    r2 = &_DATA_BASE_;
#endif

    const int result = clib4_start(argstring, arglen, sysbase);

#ifdef CLIB4_MBASEREL
    r2 = old_r2;
#endif

    return result;
}
