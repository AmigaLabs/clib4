/*
 * $Id: cyg_profile.c,v 1.0 2026-12-31 12:00:00 clib4devs Exp $
 *
 * What -finstrument-functions calls at the start and the end of each
 * function. They do nothing, so that such a program can be linked as it is;
 * they are weak, so its own functions of these names are used if it has any.
 */
#define HOOK __attribute__((weak, no_instrument_function))

extern void __cyg_profile_func_enter(void *function, void *call_site) HOOK;
extern void __cyg_profile_func_exit(void *function, void *call_site) HOOK;

void
__cyg_profile_func_enter(void *function, void *call_site) {
    (void) function;
    (void) call_site;
}

void
__cyg_profile_func_exit(void *function, void *call_site) {
    (void) function;
    (void) call_site;
}
