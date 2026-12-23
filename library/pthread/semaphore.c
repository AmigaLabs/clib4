/*
	Copyright (C) 2015 Szilard Biro
	Copyright (C) 2018 Harry Sintonen

	This software is provided 'as-is', without any express or implied
	warranty.	In no event will the authors be held liable for any damages
	arising from the use of this software.

	Permission is granted to anyone to use this software for any purpose,
	including commercial applications, and to alter it and redistribute it
	freely, subject to the following restrictions:

	1. The origin of this software must not be misrepresented; you must not
		 claim that you wrote the original software. If you use this software
		 in a product, an acknowledgment in the product documentation would be
		 appreciated but is not required.
	2. Altered source versions must be plainly marked as such, and must not be
		 misrepresented as being the original software.
	3. This notice may not be removed or altered from any source distribution.
*/

#ifndef _STDIO_HEADERS_H
#include "stdio_headers.h"
#endif /* _STDIO_HEADERS_H */

#ifndef _UNISTD_HEADERS_H
#include "unistd_headers.h"
#endif /* _UNISTD_HEADERS_H */

#include <errno.h>
#include <stdarg.h>

#include "common.h"
#include "semaphore.h"

/* A named semaphore. sem_open() hands out a pointer to the sem_t at its
   start; the rest is private bookkeeping, so that sem_unlink() can leave
   the semaphore to those who still have it open. */
struct named_semaphore {
    sem_t sem;
    int open_count;     /* sem_open() calls not yet matched by sem_close() */
    BOOL unlinked;      /* name removed; freed by the last sem_close() */
};

/* Named semaphores that still have a name, and those unlinked while still
   open. Both are guarded by sema_sem. */
static struct List semaphores;
static struct List unlinked_semaphores;
static struct SignalSemaphore sema_sem;
static pthread_once_t once_control = PTHREAD_ONCE_INIT;

static void _Init_Semaphore(void) {
    InitSemaphore(&sema_sem);
    NEWLIST(&semaphores);
    NEWLIST(&unlinked_semaphores);
}

/* Is sem in list? */
static BOOL
in_list(struct List *list, const sem_t *sem) {
    struct _Node *node;

    for (node = (struct _Node *) list->lh_Head;
         node->ln_Succ != NULL;
         node = node->ln_Succ) {
        if (node == &sem->node)
            return TRUE;
    }

    return FALSE;
}

/* Free a named semaphore nobody has open any more. */
static void
free_named_semaphore(struct named_semaphore *named) {
    pthread_mutex_destroy(&named->sem.lock);
    pthread_cond_destroy(&named->sem.count_nonzero);
    free(named);
}

/* Find a named semaphore. sem_t's node is not an exec struct Node (its
   ln_Name is at a different offset), so exec's FindName() cannot be used;
   only ln_Succ and ln_Pred, which AddTail() and Remove() use, match. */
static sem_t *
find_semaphore(const char *name) {
    struct _Node *node;

    for (node = (struct _Node *) semaphores.lh_Head;
         node->ln_Succ != NULL;
         node = node->ln_Succ) {
        if (strcmp(node->ln_Name, name) == 0)
            return (sem_t *) node;
    }

    return NULL;
}

sem_t *
sem_open(const char *name, int oflag, ...) {
    struct named_semaphore *named;
    sem_t *sem;
    unsigned int value = 0;

    /* The mode and the initial value follow oflag only with O_CREAT. The
     * mode is not used. */
    if (oflag & O_CREAT) {
        va_list ap;

        va_start(ap, oflag);
        (void) va_arg(ap, mode_t);
        value = va_arg(ap, unsigned int);
        va_end(ap);
    }

    pthread_once(&once_control, _Init_Semaphore);

    if (name == NULL) {
        errno = EINVAL;
        return SEM_FAILED;
    }

    ObtainSemaphore(&sema_sem);
    sem = find_semaphore(name);
    if (sem != NULL) {
        if ((oflag & (O_CREAT | O_EXCL)) == (O_CREAT | O_EXCL)) {
            ReleaseSemaphore(&sema_sem);
            errno = EEXIST;
            return SEM_FAILED;
        }
    } else {
        if (!(oflag & O_CREAT)) {
            ReleaseSemaphore(&sema_sem);
            errno = ENOENT;
            return SEM_FAILED;
        }

        named = malloc(sizeof(*named) + strlen(name) + 1);
        if (named == NULL) {
            ReleaseSemaphore(&sema_sem);
            errno = ENOMEM;
            return SEM_FAILED;
        }

        sem = &named->sem;
        if (sem_init(sem, 0, value)) {
            free(named);
            ReleaseSemaphore(&sema_sem);
            return SEM_FAILED;
        }
        named->open_count = 0;
        named->unlinked = FALSE;
        sem->node.ln_Name = (char *) (named + 1);
        strcpy(sem->node.ln_Name, name);
        AddTail(&semaphores, (struct Node *) sem);
    }
    ((struct named_semaphore *) sem)->open_count++;
    ReleaseSemaphore(&sema_sem);

    return sem;
}

int
sem_close(sem_t *sem) {
    struct named_semaphore *named;

    pthread_once(&once_control, _Init_Semaphore);

    ObtainSemaphore(&sema_sem);

    /* Only a semaphore sem_open() returned can be closed. */
    if (sem == NULL || (!in_list(&semaphores, sem) && !in_list(&unlinked_semaphores, sem))) {
        ReleaseSemaphore(&sema_sem);
        errno = EINVAL;
        return -1;
    }

    named = (struct named_semaphore *) sem;
    if (named->open_count > 0)
        named->open_count--;

    /* POSIX: an unlinked semaphore is destroyed when the last process that
       has it open closes it. */
    if (named->unlinked && named->open_count == 0) {
        Remove((struct Node *) sem);
        free_named_semaphore(named);
    }

    ReleaseSemaphore(&sema_sem);

    return 0;
}

int
sem_unlink(const char *name) {
    struct named_semaphore *named;
    sem_t *sem;

    pthread_once(&once_control, _Init_Semaphore);

    if (name == NULL) {
        errno = EINVAL;
        return -1;
    }

    ObtainSemaphore(&sema_sem);
    sem = find_semaphore(name);

    if (sem == NULL) {
        ReleaseSemaphore(&sema_sem);
        errno = ENOENT;
        return -1;
    }

    /* The name goes at once, so that a later sem_open() with O_CREAT makes
       a new semaphore. The semaphore itself lives on, unchanged, while it
       is still open (POSIX: destruction is postponed until every reference
       is closed with sem_close()). */
    Remove((struct Node *) sem);
    named = (struct named_semaphore *) sem;
    if (named->open_count > 0) {
        named->unlinked = TRUE;
        AddTail(&unlinked_semaphores, (struct Node *) sem);
    } else {
        free_named_semaphore(named);
    }
    ReleaseSemaphore(&sema_sem);

    return 0;
}

int
sem_init(sem_t *sem, int pshared, unsigned int value) {
    (void) (pshared);
    if (sem == NULL || value > (unsigned int) SEM_VALUE_MAX) {
        errno = EINVAL;
        return -1;
    }

    sem->value = value;
    sem->waiters_count = 0;
    pthread_mutex_init(&sem->lock, NULL);
    pthread_cond_init(&sem->count_nonzero, NULL);

    return 0;
}

int
sem_destroy(sem_t *sem) {
    if (sem == NULL) {
        errno = EINVAL;
        return -1;
    }

    if (pthread_mutex_trylock(&sem->lock) != 0) {
        errno = EBUSY;
        return -1;
    }

    /* A thread waiting in sem_wait() has released the lock in
       pthread_cond_wait(), so the lock alone does not show it. */
    if (sem->waiters_count > 0) {
        pthread_mutex_unlock(&sem->lock);
        errno = EBUSY;
        return -1;
    }

    pthread_mutex_unlock(&sem->lock);
    pthread_mutex_destroy(&sem->lock);
    pthread_cond_destroy(&sem->count_nonzero);
    sem->value = sem->waiters_count = 0;

    return 0;
}

int
sem_trywait(sem_t *sem) {
    int result = 0;

    if (sem == NULL) {
        errno = EINVAL;
        return -1;
    }

    pthread_mutex_lock(&sem->lock);

    if (sem->value > 0)
        sem->value--;
    else
        result = EAGAIN;

    pthread_mutex_unlock(&sem->lock);

    if (result != 0) {
        errno = result;
        return -1;
    }

    return 0;
}

int
sem_timedwait(sem_t *sem, const struct timespec *abstime) {
    int result = 0;

    if (sem == NULL) {
        errno = EINVAL;
        return -1;
    }

    pthread_mutex_lock(&sem->lock);

    sem->waiters_count++;

    while (sem->value == 0 && result == 0)
        result = pthread_cond_timedwait(&sem->count_nonzero, &sem->lock, abstime);

    sem->waiters_count--;

    if (result != 0) {
        pthread_mutex_unlock(&sem->lock);
        errno = result;
        return -1;
    }

    sem->value--;

    pthread_mutex_unlock(&sem->lock);

    return 0;
}

int
sem_wait(sem_t *sem) {
    return sem_timedwait(sem, NULL);
}

int
sem_post(sem_t *sem) {
    if (sem == NULL) {
        errno = EINVAL;
        return -1;
    }

    pthread_mutex_lock(&sem->lock);

    if (sem->value >= SEM_VALUE_MAX) {
        pthread_mutex_unlock(&sem->lock);
        errno = EOVERFLOW;
        return -1;
    }

    sem->value++;

    if (sem->waiters_count > 0)
        pthread_cond_signal(&sem->count_nonzero);

    pthread_mutex_unlock(&sem->lock);

    return 0;
}

int
sem_getvalue(sem_t *sem, int *sval) {

    if (sem == NULL || sval == NULL) {
        errno = EINVAL;
        return -1;
    }

    // Acquire the lock to read semaphore state consistently
    pthread_mutex_lock(&sem->lock);
    if (sem->waiters_count > 0)
        *sval = -sem->waiters_count;
    else
        *sval = sem->value;
    pthread_mutex_unlock(&sem->lock);

    return 0;
}
