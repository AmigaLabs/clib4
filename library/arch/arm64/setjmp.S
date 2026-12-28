/*
 * setjmp.S - setjmp, longjmp and the signal variants, for AArch64 (AAPCS64,
 * 32-bit pointers).
 *
 * The environment is the 464-byte __jmp_buf (58 doublewords, so 8-byte
 * aligned) followed by the __mask_was_saved word that sigjmp.c maintains. The
 * callee-saved state of AAPCS64 is x19-x28, the frame pointer x29, the link
 * register x30, sp, and the low halves d8-d15 of v8-v15. The doublewords used:
 *       0..72   x19..x28
 *      80       x29
 *      88       x30     (the return address of the setjmp call)
 *      96       sp
 *     104..160  d8..d15
 * The rest of the __jmp_buf is unused on AArch64.
 *
 * setjmp returns 0. longjmp returns its value, or 1 when that value is 0, as
 * the C standard requires. __sigsetjmp leaves the signal mask to __sigjmp_save,
 * the C routine that also records __mask_was_saved, and returns its result (0).
 *
 * No part of this file is derived from any AmigaOS implementation.
 */

	.text

	.macro	SAVE_STATE
	stp	x19, x20, [x0, #0]
	stp	x21, x22, [x0, #16]
	stp	x23, x24, [x0, #32]
	stp	x25, x26, [x0, #48]
	stp	x27, x28, [x0, #64]
	stp	x29, x30, [x0, #80]
	mov	x2, sp
	str	x2, [x0, #96]
	stp	d8, d9, [x0, #104]
	stp	d10, d11, [x0, #120]
	stp	d12, d13, [x0, #136]
	stp	d14, d15, [x0, #152]
	.endm

	.globl	setjmp
	.type	setjmp, %function
	.p2align 2
setjmp:
	SAVE_STATE
	mov	w0, #0
	ret
	.size	setjmp, .-setjmp

	.globl	_setjmp
	.type	_setjmp, %function
	.p2align 2
_setjmp:
	/* No signal mask saved: __sigjmp_save records savemask 0. */
	mov	w1, #0
	b	__sigsetjmp
	.size	_setjmp, .-_setjmp

	.globl	__sigsetjmp
	.type	__sigsetjmp, %function
	.p2align 2
__sigsetjmp:
	SAVE_STATE
	/* Tail call: __sigjmp_save(env, savemask) sets __mask_was_saved and
	 * returns 0, which goes straight back to our caller. */
	b	__sigjmp_save
	.size	__sigsetjmp, .-__sigsetjmp

	.globl	longjmp
	.type	longjmp, %function
	.p2align 2
longjmp:
	ldp	x19, x20, [x0, #0]
	ldp	x21, x22, [x0, #16]
	ldp	x23, x24, [x0, #32]
	ldp	x25, x26, [x0, #48]
	ldp	x27, x28, [x0, #64]
	ldp	x29, x30, [x0, #80]
	ldr	x2, [x0, #96]
	mov	sp, x2
	ldp	d8, d9, [x0, #104]
	ldp	d10, d11, [x0, #120]
	ldp	d12, d13, [x0, #136]
	ldp	d14, d15, [x0, #152]
	cmp	w1, #0
	csinc	w0, w1, wzr, ne
	ret
	.size	longjmp, .-longjmp

	.globl	_longjmp
	.type	_longjmp, %function
	.p2align 2
_longjmp:
	b	longjmp
	.size	_longjmp, .-_longjmp

	.section	.note.GNU-stack,"",%progbits
