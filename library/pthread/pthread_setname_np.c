/*
  $Id: pthread_setname_np.c,v 1.00 2022-07-18 12:09:49 clib4devs Exp $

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

int
pthread_setname_np(pthread_t thread, const char *name) {
    ThreadInfo *inf;

    if (name == NULL)
        return ERANGE;

    inf = GetThreadInfo(thread);

    if (inf == NULL)
        return ERANGE;

    /* Up to NAMELEN - 1 bytes on every thread, the main one included */
    if (strlen(name) + 1 > NAMELEN)
        return ERANGE;

    /* The name is kept in the thread's own buffer. A thread started by
     * pthread_create() also shows it as its task's name, whose buffer was
     * made NAMELEN bytes long for this; the main thread's task name belongs
     * to the program's process and is left alone. */
    strncpy(inf->name, name, NAMELEN);

    if (inf->parent != NULL)
        strncpy(GetNodeName(inf->task), name, NAMELEN);

    return 0;
}