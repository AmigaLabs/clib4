/*
 * getsp.c - the stack pointer, for ARM.
 *
 * The PowerPC routine copies r1, the stack pointer. On ARM and AArch64 it is sp.
 *
 * No part of this file is derived from any AmigaOS implementation.
 */

#include <stdint.h>

uintptr_t
__get_sp(void)
{
    uintptr_t sp;

#if defined(__aarch64__)
    unsigned long long sp64;

    __asm__ __volatile__("mov %0, sp" : "=r"(sp64));
    sp = (uintptr_t)sp64;
#else
    __asm__ __volatile__("mov %0, sp" : "=r"(sp));
#endif
    return sp;
}
