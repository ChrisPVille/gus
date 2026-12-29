/* os_fpu_m68k.S -- arithmetic on the CMMC-68's FPU card (MC68881/68882), for
 * NetBSD. Registers, commands and the way to talk to the chip are those of
 * the owner's libfp882 (Makefile: FP882); its own routines are not linked,
 * because they replace the compiler's arithmetic and need the card.
 *
 * FP0 is for single operations, FP1 only for the running sum. The chip rounds
 * to double, except for the routines that work on FmX: they leave it rounding
 * to 64 bits, since they mostly follow each other, and note that in `wide`. */
#include "fp882asm.h"

#define D FP882_FMT_D
#define X FP882_FMT_X
#define L FP882_FMT_L
#define MOVE FP882_OP_MOVE
#define OPERAND FP882_OPERAND(%a0)

	.bss
wide:	.space	2

/* Loads the FPCR from d0. */
#define PRECISION \
	FPCMD	FP882_CMD_CR_IN(FP882_CR_FPCR); \
	FPWAIT; \
	move.l	%d0,OPERAND

	.text
	.even
to_double:
	clr.b	wide
	move.l	#FP882_FPCR_DEFAULT,%d0
	PRECISION
	rts
to_wide:
	st	wide
	moveq	#FP882_FPCR_PX,%d0
	PRECISION
	rts

/* Registers for a routine that rounds to double, or to 64 bits; changes d0
 * when it has to switch. */
#define DOUBLE \
	FPSETUP; \
	tst.b	wide; \
	beq.s	8f; \
	bsr	to_double; \
8:
#define WIDE \
	FPSETUP; \
	tst.b	wide; \
	bne.s	8f; \
	bsr	to_wide; \
8:

/* The pointer to the operand is fetched while the chip takes the command. */
#define LOAD(op, reg, arg) \
	FPCMD	FP882_CMD_MR(op, D, reg); \
	move.l	arg(%sp),%a1; \
	FPWAIT; \
	move.l	(%a1)+,OPERAND; \
	move.l	(%a1),OPERAND

#define STORE(reg) \
	FPCMD	FP882_CMD_OUT(D, reg); \
	move.l	4(%sp),%a1; \
	FPWAIT; \
	move.l	OPERAND,(%a1)+; \
	move.l	OPERAND,(%a1)

/* void f(FmNum *r, const FmNum *a, const FmNum *b), and f(r, a). */
#define DYADIC(name, op) \
FUNC(name) \
	DOUBLE; \
	LOAD(MOVE, 0, 8); \
	LOAD(op, 0, 12); \
	STORE(0); \
	rts; \
END(name)

#define MONADIC(name, op) \
FUNC(name) \
	DOUBLE; \
	LOAD(op, 0, 8); \
	STORE(0); \
	rts; \
END(name)

DYADIC(os_fpu_add, FP882_OP_ADD)
DYADIC(os_fpu_sub, FP882_OP_SUB)
DYADIC(os_fpu_mul, FP882_OP_MUL)
DYADIC(os_fpu_div, FP882_OP_DIV)
MONADIC(os_fpu_sqrt, FP882_OP_SQRT)
MONADIC(os_fpu_sin, FP882_OP_SIN)
MONADIC(os_fpu_cos, FP882_OP_COS)
MONADIC(os_fpu_tan, FP882_OP_TAN)
MONADIC(os_fpu_atan, FP882_OP_ATAN)
MONADIC(os_fpu_exp, FP882_OP_ETOX)
MONADIC(os_fpu_ln, FP882_OP_LOGN)
MONADIC(os_fpu_log10, FP882_OP_LOG10)
MONADIC(os_fpu_asin, FP882_OP_ASIN)
MONADIC(os_fpu_acos, FP882_OP_ACOS)

/* The running sum: set(a), add(a), get(r). */
FUNC(os_fpu_sum_set)
	FPSETUP
	LOAD(MOVE, 1, 4)
	rts
END(os_fpu_sum_set)

FUNC(os_fpu_sum_add)
	DOUBLE
	LOAD(FP882_OP_ADD, 1, 4)
	rts
END(os_fpu_sum_add)

FUNC(os_fpu_sum_get)
	FPSETUP
	STORE(1)
	rts
END(os_fpu_sum_get)

/* int os_fpu_value(int op, FmVal *a, const FmVal *b): a = a op b, for values
 * that are integers or doubles, with the type in the first byte and the
 * number from the fifth. op is 0..3 for + - * /. Returns 0 and leaves a as it
 * was if the result needs a second look: it is 0, infinite, or so small that
 * it may have been rounded twice. */
#define INT 1				/* FMV_INT, FMV_NUM */
#define NUM 2
FUNC(os_fpu_value)
	DOUBLE
	move.l	8(%sp),%a1
	cmp.b	#INT,(%a1)
	beq.s	2f
	FPCMD	FP882_CMD_MR(MOVE, D, 0)
	addq.l	#4,%a1
	FPWAIT
	move.l	(%a1)+,OPERAND
	move.l	(%a1),OPERAND
	bra.s	3f
2:	FPCMD	FP882_CMD_MR(MOVE, L, 0)
	FPWAIT
	move.l	4(%a1),OPERAND
3:	move.w	6(%sp),%d0
	add.w	%d0,%d0
	move.w	6f(%pc,%d0.w),%d0
	move.l	12(%sp),%a1
	cmp.b	#INT,(%a1)
	beq.s	4f
	add.w	#FP882_CMD_MR(0, D, 0)-FP882_CMD_MR(0, L, 0),%d0
	move.w	%d0,FP882_COMMAND(%a0)
	addq.l	#4,%a1
	FPWAIT
	move.l	(%a1)+,OPERAND
	move.l	(%a1),OPERAND
	bra.s	5f
4:	move.w	%d0,FP882_COMMAND(%a0)
	FPWAIT
	move.l	4(%a1),OPERAND
5:	FPCMD	FP882_CMD_OUT(D, 0)
	move.l	8(%sp),%a1
	FPWAIT
	move.l	OPERAND,%d0
	move.l	OPERAND,%d1
	move.l	%d0,%a0			/* PLAIN() of fmnum.c */
	swap	%d0
	and.w	#0x7FFF,%d0
	sub.w	#0x0020,%d0
	cmp.w	#0x7FD0,%d0
	bcc.s	7f
	move.w	#NUM<<8,(%a1)
	addq.l	#4,%a1
	move.l	%a0,(%a1)+
	move.l	%d1,(%a1)
	moveq	#1,%d0
	rts
7:	moveq	#0,%d0
	rts
6:	.word	FP882_CMD_MR(FP882_OP_ADD, L, 0)
	.word	FP882_CMD_MR(FP882_OP_SUB, L, 0)
	.word	FP882_CMD_MR(FP882_OP_MUL, L, 0)
	.word	FP882_CMD_MR(FP882_OP_DIV, L, 0)
END(os_fpu_value)

/* int os_fpu_round(FmNum *r, const FmNum *a, u32 k): the whole number nearest
 * to a k, divided by k, for |a k| < 2^30. Returns 0 if a k is within 2^-16 of
 * the middle between two of them. */
FUNC(os_fpu_round)
	DOUBLE
	LOAD(MOVE, 0, 8)
	FPCMD	FP882_CMD_MR(FP882_OP_MUL, L, 0)
	FPWAIT
	move.l	12(%sp),OPERAND
	FPCMD	FP882_CMD_OUT(L, 0)
	FPWAIT
	move.l	OPERAND,%a1		/* n, the nearest */
	FPCMD	FP882_CMD_MR(FP882_OP_SUB, L, 0)
	FPWAIT
	move.l	%a1,OPERAND
	FPCMD	FP882_CMD_OUT(FP882_FMT_S, 0)
	FPWAIT
	move.l	OPERAND,%d0		/* what was cut off, as a float */
	add.l	%d0,%d0
	cmp.l	#0x3EFFFE00<<1,%d0	/* 0.5 - 2^-16 */
	bcc.s	7f
	move.l	%a1,%d0
	beq.s	6f
	FPCMD	FP882_CMD_MR(MOVE, L, 0)
	FPWAIT
	move.l	%d0,OPERAND
	FPCMD	FP882_CMD_MR(FP882_OP_DIV, L, 0)
	FPWAIT
	move.l	12(%sp),OPERAND
	STORE(0)
	moveq	#1,%d0
	rts
6:	move.l	4(%sp),%a1
	clr.l	(%a1)+
	clr.l	(%a1)
	moveq	#1,%d0
	rts
7:	moveq	#0,%d0
	rts
END(os_fpu_round)

/* ---- 64 bits of precision ----
 * FmX (form_int.h): hi, lo, the exponent and a byte that is 1 below zero. The
 * chip has the same with another exponent, which comes first. */

/* The operand at a1 for a command that has been given. Uses d0. */
#define PUT_X \
	moveq	#0,%d0; \
	tst.l	(%a1); \
	beq.s	7f; \
	move.w	8(%a1),%d0; \
	add.w	#0x3FFF,%d0; \
	tst.b	10(%a1); \
	beq.s	6f; \
	bset	#15,%d0; \
6:	swap	%d0; \
7:	FPWAIT; \
	move.l	%d0,OPERAND; \
	move.l	(%a1)+,OPERAND; \
	move.l	(%a1),OPERAND

/* FP0 to where the first argument points. */
get_x:
	FPCMD	FP882_CMD_OUT(X, 0)
	move.l	8(%sp),%a1		/* above the return address */
	FPWAIT
	move.l	OPERAND,%d0
	move.l	OPERAND,(%a1)
	move.l	OPERAND,4(%a1)
	swap	%d0
	tst.l	(%a1)
	beq.s	2f
	add.w	%d0,%d0
	scs	10(%a1)
	neg.b	10(%a1)
	lsr.w	#1,%d0
	sub.w	#0x3FFF,%d0
	move.w	%d0,8(%a1)
	rts
2:	clr.w	8(%a1)
	clr.b	10(%a1)
	rts

/* void f(FmX *r, const FmX *a, const FmX *b), and f(r, a). */
#define DYADIC_X(name, op) \
FUNC(name) \
	WIDE; \
	FPCMD	FP882_CMD_MR(MOVE, X, 0); \
	move.l	8(%sp),%a1; \
	PUT_X; \
	FPCMD	FP882_CMD_MR(op, X, 0); \
	move.l	12(%sp),%a1; \
	PUT_X; \
	bsr	get_x; \
	rts; \
END(name)

#define MONADIC_X(name, op) \
FUNC(name) \
	WIDE; \
	FPCMD	FP882_CMD_MR(op, X, 0); \
	move.l	8(%sp),%a1; \
	PUT_X; \
	bsr	get_x; \
	rts; \
END(name)

DYADIC_X(os_fpu_addx, FP882_OP_ADD)
DYADIC_X(os_fpu_subx, FP882_OP_SUB)
DYADIC_X(os_fpu_mulx, FP882_OP_MUL)
DYADIC_X(os_fpu_divx, FP882_OP_DIV)
MONADIC_X(os_fpu_atanx, FP882_OP_ATAN)
MONADIC_X(os_fpu_expx, FP882_OP_ETOX)
MONADIC_X(os_fpu_lnx, FP882_OP_LOGN)

/* void os_fpu_power(FmNum *r, const FmNum *a, const FmNum *b): e^(b ln a),
 * with 64 bits on the way. */
FUNC(os_fpu_power)
	WIDE
	LOAD(FP882_OP_LOGN, 0, 8)
	LOAD(FP882_OP_MUL, 0, 12)
	FPCMD	FP882_CMD_RR(FP882_OP_ETOX, 0, 0)
	FPWAIT
	STORE(0)
	rts
END(os_fpu_power)
