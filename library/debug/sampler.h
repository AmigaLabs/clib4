/*
 * $Id: debug_sampler.h,v 1.0 2026-12-31 00:00:00 clib4devs Exp $
 */

#ifndef _DEBUG_SAMPLER_H
#define _DEBUG_SAMPLER_H

/* In libOpen when the main task's CPU time is counted, and in libClose while the program is still there. Nothing
 * happens without CLIB4_PROFILE. */
extern void __sampler_start(struct _clib4 *__clib4);
extern void __sampler_end(struct _clib4 *__clib4);
/* A task of the program begins or has ended, which it says itself; its CPU time is in CC (time/cpu_clock.c). */
extern void __sampler_add(struct _clib4 *__clib4, struct Task *task, const struct __cpu_clock *cc);
extern void __sampler_remove(struct _clib4 *__clib4, struct Task *task);

#endif /* _DEBUG_SAMPLER_H */
