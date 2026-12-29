/*
 * $Id: stdlib_protos.h,v 1.18 2010-10-20 13:50:17 clib4devs Exp $
*/

#ifndef _STDLIB_PROTOS_H
#define _STDLIB_PROTOS_H

#ifndef EXEC_TASKS_H
#include <exec/tasks.h>
#endif /* EXEC_TASKS_H */

#ifndef _STDDEF_H
#include <stddef.h>
#endif /* _STDDEF_H */

#ifndef _STDLIB_MEMORY_H
#include "stdlib_memory.h"
#endif /* _STDLIB_MEMORY_H */

#ifndef PROTO_DOS_H
#include <proto/dos.h>
#endif /* PROTO_DOS_H */

#ifndef PROTO_EXEC_H
#include <proto/exec.h>
#endif /* PROTO_EXEC_H */

#ifndef _DEBUG_H
#include "debug/debug.h"
#endif /* _DEBUG_H */

#include <dos.h>

extern int __timezone_init(void);
extern void __timezone_exit(void);

/* stdlib_atexit.c */
extern void __exit_trap_trigger(void);

/* stdlib_showerror.c */
extern void __show_error(const char *message);

/* stdlib_get_sp.c/stdlib_get_sp.s/stdlib_get_sp.asm */
extern void *__get_sp(void);

/* stdlib_wildcard_expand.c */
extern int __wildcard_quote_parameter(unsigned int parameter);
extern int __wildcard_expand_init(void);

/* stdlib_exit.c */
extern void _exit(int return_code);

extern BOOL reent_init(struct _clib4 *__clib4, BOOL fallback);
extern void reent_exit(struct _clib4 *__clib4);

/* signal_checkabort.c */
extern int32 _start(STRPTR argstring, int32 arglen, struct ExecBase *sysbase);

extern void __abort(void);

/* stdlib_assertion_failure.c */
extern void __assertion_failure(const char *file_name, int line_number, const char *expression);

/* stdlib_set_process_window.c */
extern APTR __set_process_window(APTR new_window_pointer);

/* stdlib_set_errno.c */
extern void __set_errno(int new_errno);
extern void __set_errno_r(struct _clib4 *__clibt4, int new_errno);

/* stdlib_get_errno.c */
extern int __get_errno(void);

/* stdlib_semaphore.c */
extern struct SignalSemaphore *__create_semaphore(void);
extern void __delete_semaphore(struct SignalSemaphore *semaphore);
extern APTR __create_mutex(void);
extern APTR __create_recursive_mutex(void);
extern void __delete_mutex(APTR mutex);

/* random functions */
extern void *savestate(void);
extern void loadstate(uint32_t *state);

extern void __srandom(unsigned seed);
extern void *__malloc_r(struct _clib4 *__clib4, size_t size);
extern void *__malloc_aligned_r(struct _clib4 *__clib4, size_t size, int32_t alignment);
extern void *__calloc_r(struct _clib4 *__clib4, size_t num_elements, size_t element_size);
extern size_t __malloc_usable_size_r(struct _clib4 *__clib4, const void *ptr);

extern uint32_t lcg31(uint32_t x);
extern uint64_t lcg64(uint64_t x);

extern char *__randname(char *template);

extern int *__h_errno_r(struct _clib4 *__clib4);
extern int *__errno_r(struct _clib4 *__clib4);

#define errno_r (*__errno_r(__clib4))
extern int *__errno_r(struct _clib4 *__clib4);
#define h_errno_r (*__h_errno_r(__clib4))
extern int *__h_errno_r(struct _clib4 *__clib4);

extern struct DOSIFace *IDOS;
extern struct ExecIFace *IExec;
extern struct MMUIFace  *__IMMU; /* cached MMU interface from libInit */

/* ARM is built with -Os, where a plain C99 inline is not always inlined, and the call then
 * needs an external definition that nothing provides. static makes each use local. */
#if defined(__arm__) || defined(__aarch64__) || \
	(defined(__GNUC__) && __GNUC__ == 8)
#define CLIB4_INLINE static inline
#else
#define CLIB4_INLINE inline
#endif

/* kill.c: raise the signals kill() left pending that are not in keep and
 * not blocked; TRUE when one has a handler (run only if run_handlers) */
extern BOOL __kill_deliver(struct _clib4 *__clib4, uint32 keep, BOOL run_handlers);

/* The signal kill() from another program rings, for a wait on the main
 * process (another thread does not own that bit) */
static inline uint32
__kill_wake_mask(struct _clib4 *__clib4) {
	return ((struct Task *)__clib4->self == (IExec->FindTask)(NULL)) ? __clib4->__kill_wake_signal : 0;
}

/* Faster __check_abort version used when __clib4 is available in the caller function */
CLIB4_INLINE void
__check_abort_f(struct _clib4 *__clib4) {
	/* Another thread ended the process (_exit() on a pthread): the main
	 * process leaves through its own exit path with that thread's value.
	 * Not gated by __check_abort_enabled, which abort() clears. */
	if (__clib4->__exit_requested &&
		(struct Task *)__clib4->self == (IExec->FindTask)(NULL)) {
		/* Taken once: the exit path itself calls in here and joins. */
		__clib4->__exit_requested = FALSE;
		_exit(__clib4->__exit_value);
	}
	/* Signals sent by kill() from another process (see kill.c) */
	if (__clib4->__kill_pending != 0 &&
		(struct Task *)__clib4->self == (IExec->FindTask)(NULL)) {
		uint32 pending = __atomic_exchange_n(&__clib4->__kill_pending, 0, __ATOMIC_SEQ_CST);
		int sig;

		/* Bit sig, as sigmask() sets it */
		for (sig = 1; sig < 32 && pending != 0; sig++) {
			if (pending & (1U << sig)) {
				pending &= ~(1U << sig);
				raise(sig);
			}
		}
	}
	if (__clib4->__check_abort_enabled &&
		(IDOS->CheckSignal)(__clib4->__break_signal_mask)) {
		/* If we aren't on the main thread, skip it because checking it on ITIMER_TASK etc can run into a deadlock */
		if( (struct Task *)__clib4->self == (IExec->FindTask)(NULL) ) {
			SHOWMSG("Raise SIGINT");
			raise(SIGINT);
		}
		else {
			SHOWMSG("Signal CTRL-C to main Process");
			(IExec->Signal)((struct Task *)__clib4->self, SIGBREAKF_CTRL_C);
		}
	}
}

/* What struct _clib4's __thread_wait_hook is told or asked by the calling
 * thread. It does nothing and answers FALSE for the main thread, a task that
 * libpthread did not start and a thread that is already ending.
 *
 * exit() ends the threads that its cancel did not end when all of them wait
 * in the library at the same time: then none is left that could still do
 * something. They are woken with SIGBREAKF_CTRL_C, and only then, so a wait
 * that is not the end of its thread is never cut short. */
#define THREAD_WAITS   0    /* begins to wait */
#define THREAD_WAITED  1    /* waits no more: TRUE if the thread is to end */
#define THREAD_ENDS    2    /* ends the thread, does not return: after THREAD_WAITED said so */
#define THREAD_EXITS   3    /* called exit(): while the main thread does as well, does not return */
#define THREAD_LEFT    4    /* is it one that the exit has not ended so far? */
#define THREAD_CANCELLED 5  /* was it cancelled, with the signal that SIGALRM has too? */

CLIB4_INLINE int
__thread_wait_f(struct _clib4 *__clib4, int op) {
	int (*hook)(int) = __clib4->__thread_wait_hook;

	return (hook != NULL && (struct Task *)__clib4->self != (IExec->FindTask)(NULL)) ? hook(op) : FALSE;
}

/* At the end of a call that waited, where it holds nothing any more, and
 * before __check_abort_f(), which would pass the break to the main thread. */
CLIB4_INLINE void
__thread_waited_f(struct _clib4 *__clib4) {
	if (__thread_wait_f(__clib4, THREAD_WAITED))
		__thread_wait_f(__clib4, THREAD_ENDS);
}

CLIB4_INLINE void
__check_abort(void) {
    struct _clib4 *__clib4 = __CLIB4;

	__check_abort_f(__clib4);	
}

#endif /* _STDLIB_PROTOS_H */
