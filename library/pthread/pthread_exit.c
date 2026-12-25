/*
  $Id: pthread_exit.c,v 1.00 2022-07-18 12:09:49 clib4devs Exp $

  Copyright (C) 2014 Szilard Biro
  Copyright (C) 2018 Harry Sintonen
  Copyright (C) 2019 Stefan "Bebbo" Franke - AmigaOS 3 port

  This software is provided 'as-is', without any express or implied
  warranty.  In no event will the authors be held liable for any damages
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

#ifndef _TIME_HEADERS_H
#include "time_headers.h"
#endif /* _TIME_HEADERS_H */

#ifndef _STDIO_HEADERS_H
#include "stdio_headers.h"
#endif /* _STDIO_HEADERS_H */

#ifndef _UNISTD_HEADERS_H
#include "unistd_headers.h"
#endif /* _UNISTD_HEADERS_H */

#include "common.h"
#include "pthread.h"

void
pthread_exit(void *value_ptr) {
    pthread_t thread = pthread_self();
	CleanupHandler *handler;
    ThreadInfo *inf = GetThreadInfo(thread);
	if (inf == &threads[0]) {
		/* POSIX: pthread_exit from the main thread should terminate the calling
		 * thread while allowing other threads to continue running, then perform
		 * process cleanup equivalent to exit(). On AmigaOS we cannot detach the
		 * main thread, so we run cleanup handlers and call exit(0), which
		 * triggers __pthread_exit_func to join remaining threads. */
		inf->ret = value_ptr;
		while ((handler = (CleanupHandler *)RemTail((struct List *)&inf->cleanup))) {
			if (handler->routine)
				handler->routine(handler->arg);
			free(handler);
		}
		exit(0);
		return; /* unreachable, silences compiler warning */
	}
	if (inf->status == THREAD_STATE_TERMINATING || inf->status == THREAD_STATE_DESTRUCT) {
		/* The target thread is already terminating, cannot exit */
		return;
	}

	inf->status = THREAD_STATE_TERMINATING;
	inf->ret = value_ptr;

	if (inf->runs_nothing)
		__pthread_release_stdio();

	// execute the clean-up handlers
	while ((handler = (CleanupHandler *)RemTail((struct List *)&inf->cleanup))) {
		/* Ended with all the others: a handler could wait for one of them
		 * (POSIX: exit() runs none) */
		if (handler->routine && !inf->runs_nothing)
			handler->routine(handler->arg);
		free(handler);
	}

	/* Do NOT set THREAD_STATE_DESTRUCT here - StarterFunc will set it
	 * atomically under thread_sem after completing all cleanup (TLS
	 * destructors, timers, stack restore). Setting it here creates a
	 * window where pthread_join sees DESTRUCT and cleans up the slot
	 * while the thread is still running cleanup code in StarterFunc. */

    longjmp(inf->jmp, 1);
}