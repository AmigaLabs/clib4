#ifndef _COMMON_H
#define _COMMON_H

#include <proto/dos.h>

#include "pthread.h"
#include <sys/time.h>
#include "lock_order.h"

#define TLS_REGISTER "r2"

#undef NEWLIST
#define NEWLIST(_l)                                     \
do                                                      \
{                                                       \
    struct List *__aros_list_tmp = (struct List *)(_l), \
                *l = __aros_list_tmp;                   \
                                                        \
    l->lh_TailPred = (struct Node *)l;                \
    l->lh_Tail     = 0;                                 \
    l->lh_Head     = (struct Node *)&l->lh_Tail;      \
} while (0)

#define TIMESPEC_TO_OLD_TIMEVAL(tv, ts) {    \
    (tv)->Seconds = (ts)->tv_sec;        \
    (tv)->Microseconds = (ts)->tv_nsec / 1000; }
#define OLD_TIMEVAL_TO_TIMESPEC(tv, ts) {    \
    (ts)->tv_sec = (tv)->Seconds;        \
    (ts)->tv_nsec = (tv)->Microseconds * 1000; }

enum threadState
{
    THREAD_STATE_IDLE 			= 0,
    THREAD_STATE_RUNNING 		= 1,
    THREAD_STATE_JOINING		= 2,
    THREAD_STATE_TERMINATED		= 3,
    THREAD_STATE_CANCELED		= 4,
    THREAD_STATE_WAITING		= 5,
    THREAD_STATE_DESTRUCT		= 6,
	THREAD_STATE_TERMINATING	= 7
};

#define GetNodeName(node) ((struct Node *)node)->ln_Name

#define ForeachNode(l,n) \
    for (n=(void *)(((struct List *)(l))->lh_Head); \
    ((struct Node *)(n))->ln_Succ; \
    n=(void *)(((struct Node *)(n))->ln_Succ))

#define ForeachNodeSafe(l,n,n2) \
    for (n=(void *)(((struct List *)(l))->lh_Head); \
        (n2=(void *)((struct Node *)(n))->ln_Succ); \
        n=(void *)n2)

#define SIGB_PARENT SIGBREAKB_CTRL_F
#define SIGF_PARENT (1 << SIGB_PARENT)
#define SIGB_COND_FALLBACK SIGBREAKB_CTRL_E
#define SIGF_COND_FALLBACK (1 << SIGB_COND_FALLBACK)
#define SIGB_TIMER_FALLBACK SIGBREAKB_CTRL_D
#define SIGF_TIMER_FALLBACK (1 << SIGB_TIMER_FALLBACK)

#define NAMELEN 32
/*
 * Slot 0 of threads[] is the main thread's; created threads take the slots
 * from PTHREAD_FIRST_THREAD_SLOT on. A thread's pthread_t is its slot plus
 * one, so no thread, the main thread included, has the ID 0, which programs
 * commonly use to mean "no thread".
 */
#define PTHREAD_FIRST_THREAD_SLOT (1)
#define PTHREAD_SLOT_TO_ID(slot) ((pthread_t) (slot) + 1)
#define PTHREAD_BARRIER_FLAG (1UL << 31)

typedef struct {
    struct MinNode node;
    struct Task *task;
    UBYTE sigbit;
    /* Set when a signal or broadcast took this waiter off the list. */
    BOOL signalled;
} CondWaiter;

typedef struct {
    void (*destructor)(void *);
    BOOL used;
} TLSKey;

typedef struct {
    struct MinNode node;
    void (*routine)(void *);
    void *arg;
} CleanupHandler;

typedef struct {
    /* This thread's CPU time. First, as clib4.library's counting hooks find
     * it through the thread's tc_UserData, which points to the ThreadInfo. */
    struct __cpu_clock cpu;
    void *(*start)(void *);
    void *arg;
    struct Process *parent;
    int status;
    struct Process *task;
    void *ret;
    int errno_value;              /* this thread's errno (dos.h __thread_errno_hook) */
    jmp_buf jmp;
    pthread_attr_t attr;
    void *tlsvalues[PTHREAD_KEYS_MAX];
    struct MinList cleanup;
    int cancelstate;
    int canceltype;
    volatile int canceled;
    int detached;
    char name[NAMELEN];
    pthread_t thread_id;          /* My pthread_t ID assigned at creation */

	int8_t cancel_signal;
	uint32_t cancel_signal_mask;

	/* Joiner support */
    struct MinNode join_node;     /* Node for Joiners list */
	pthread_t join_thread_id;     /* Which thread is this one waiting to join? (0 = not waiting) */
    void *join_result;            /* Result passed from joined thread */
	int8_t join_signal;            /* Signal allocated by joiner for wakeup */
	uint32_t join_signal_mask;     /* Mask for join_signal */
	volatile int can_exit;         /* Flag: pthread_join has cleaned up, thread can exit */

	/* Per-thread timer device for timed waits (lazy-initialized, reused) */
	struct MsgPort timerPort;
	struct TimeRequest timerIO;
	BOOL timerOpen;

	/* For the end of the threads at exit, see below */
	volatile BOOL waiting;         /* waits in the library */
	pthread_cond_t *cond;          /* in a condition wait, with its waiter */
	CondWaiter *cond_waiter;
	BOOL runs_nothing;             /* ends without cleanup handlers and TLS destructors */

	/* A caller-given stack: the StackSwap structure, kept here and not on the stack it swaps away from */
	struct StackSwapStruct swap;
#if defined(CLIBMUT_SETJMPOUT)
	volatile int mutJumped;
#endif
} ThreadInfo;

struct newThreadMessage {
	struct Message message;
};

/* Cleanup context for cond_wait cancellation */
typedef struct {
    pthread_cond_t *cond;
    pthread_mutex_t *mutex;
    CondWaiter *waiter;
    struct IORequest *timerio;  /* NULL if no timer active */
} CondWaitCleanup;

extern struct Library *_DOSBase;
extern struct DOSIFace *_IDOS;

extern APTR thread_sem;
extern uint64 __pthread_cpu_ended;
extern struct MinList join_list; /* Global list of threads currently waiting to join */
extern ThreadInfo threads[PTHREAD_THREADS_MAX];
/* Process ids of the threads started by another thread (not by the main
 * process), by thread slot: such a thread is no DOS child of the main
 * process, so exit has to wait until its process is gone (common.h). */
extern uint32 __pthread_unparented_pids[PTHREAD_THREADS_MAX];
BOOL __pthread_process_gone(uint32 pid, ULONG max_ticks);
extern APTR tls_sem;
extern TLSKey tlskeys[PTHREAD_KEYS_MAX];

int SemaphoreIsInvalid(struct SignalSemaphore *sem);
int SemaphoreIsMine(struct SignalSemaphore *sem);
int MutexIsMine(pthread_mutex_t *mutex);
/*
 * A recursive mutex counts the locks its owner holds beyond the first in the bits of kind
 * above the type, so pthread_mutex_t keeps its layout and its static initializers. Only the
 * owner changes the count. MutexTaken records a lock just obtained; wasMine is what
 * MutexIsMine said before obtaining it.
 */
#define MUTEX_KIND(m)   ((m)->kind & 0xff)
#define MUTEX_NEST_ONE  0x100
void MutexTaken(pthread_mutex_t *mutex, int wasMine);
/*
 * exit() cancels the threads and gives them a moment to end, or to finish what
 * they do. Those still there after that are ended together as soon as all of
 * them wait in the library at the same time: in a sleep, a socket call, a
 * condition wait or for a lock. Then none is left that could need a lock which
 * another one has, so it does not matter what they hold. Until then nothing
 * changes for them: each wait goes on, and returns, as at any other time.
 */

/* Set from the start of that, and while the exit waits for the threads left. */
extern volatile BOOL __pthread_exit_runs;
extern volatile BOOL __pthread_exit_ends;
/* Does clib4.library start a program's threads itself (__reap_start_thread) and
 * does its struct _clib4 have __thread_wait_hook? No release has only one of
 * them. The size of the interface tells, not the library's version: that one
 * changes only with a release. Read from the interface the program uses:
 * opening the library here is not safe on its way out. */
BOOL __pthread_library_has_threads(void);
/* Around each wait of a thread; inf can be NULL. __pthread_wait_end() returns
 * TRUE if the thread is to end: it gives back what others could still need, and
 * calls __pthread_end_now(). Until then __pthread_wait_over() tells a loop. */
void __pthread_wait_begin(ThreadInfo *inf);
BOOL __pthread_wait_end(ThreadInfo *inf);
BOOL __pthread_wait_over(void);
void __pthread_end_now(ThreadInfo *inf);
/* Takes a waiter off the condition's list, unless a signal already did. */
void __pthread_cond_unlink(pthread_cond_t *cond, CondWaiter *waiter);
/* The main thread's: is a thread left? The second one also ends them when they
 * all wait, and sends a CTRL-C to those that wait for one by themselves. */
BOOL __pthread_any_left(void);
BOOL __pthread_exit_tick(void);
void __pthread_exit_begins(void);
void __pthread_exit_over(void);
/* exit() in a cleanup handler or a TLS destructor: the thread ends without the
 * rest of them. Returns if the calling thread is not in one. */
void __pthread_leave_handler(ThreadInfo *inf);
int __pthread_thread_wait(int op);
/* Lets go the stdio locks of a thread that ends inside the library, so that
 * the main thread can still flush and close the files. */
void __pthread_release_stdio(void);

/* The offset of __reap_start_thread in clib4.library's interface. A library whose
 * interface ends before it has no vector there, and a write to __thread_wait_hook
 * would land past the end of its struct _clib4. */
#define REAP_START_THREAD_OFFSET    4548

ThreadInfo *GetThreadInfo(pthread_t thread);
ThreadInfo *GetCurrentThreadInfo();
pthread_t GetThreadSlot(struct Task *task);
BOOL OpenTimerDevice(struct IORequest *io, struct MsgPort *mp, struct Task *task);
void CloseTimerDevice(struct IORequest *io);

// Private functions
void _pthread_clear_threadinfo(ThreadInfo *inf);
int _pthread_mutex_lazy_init(pthread_mutex_t *mutex);
void _pthread_cond_lazy_init(pthread_cond_t *cond);
void _pthread_rwlock_lazy_init(pthread_rwlock_t *lock);
int _pthread_mutex_init(pthread_mutex_t *mutex, const pthread_mutexattr_t *attr, BOOL staticinit);
void _pthread_obtain_sema(struct SignalSemaphore *sema, int shared);
int _pthread_obtain_sema_timed(struct SignalSemaphore *sema, const struct timespec *abstime, int shared);
int _pthread_cond_timedwait(pthread_cond_t *cond, pthread_mutex_t *mutex, const struct timespec *abstime, BOOL relative);
int _pthread_cond_broadcast(pthread_cond_t *cond, BOOL onlyfirst);

extern int _pthread_concur;

/* The lock order checker (lock_check.c): CLIB4_LOCK_CHECK, 0 if it is off */
extern int __pthread_lock_check;
#define LOCK_CHECK(call) do { if (__builtin_expect(__pthread_lock_check, 0)) call; } while (0)
void __lock_check_init(void);
void __lock_check_exit(void);
/* The LO_ flags are those of lock_order.h; caller is the return address of the pthread function. */
void __lock_check_taken(const void *lock, unsigned flags, void *caller);
void __lock_check_released(const void *lock, unsigned flags, void *caller);
void __lock_check_destroy(const void *lock, void *caller);
void __lock_check_forget(const void *lock);
void __lock_check_thread_end(const ThreadInfo *inf);

void set_tls_register(ThreadInfo *ti);
ThreadInfo *get_tls_register(void);

#endif