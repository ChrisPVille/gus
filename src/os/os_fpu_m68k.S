/* os_fpu_m68k.S -- arithmetic on the CMMC-68's FPU card (MC68881/68882), for
 * NetBSD. Registers, commands and the way to talk to the chip are those of
 * the owner's libfp882 (Makefile: FP882); its own routines are not linked,
 * because they replace the compiler's arithmetic and need the card.
 *
 * All take pointers to FmNum, an IEEE double: void f(r, a) and f(r, a, b).
 * FP0 is for single operations, FP1 only for the running sum. */
#include "fp882asm.h"

#define D FP882_FMT_D
#define MOVE FP882_OP_MOVE
#define OPERAND FP882_OPERAND(%a0)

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

#define DYADIC(name, op) \
FUNC(name) \
	FPSETUP; \
	LOAD(MOVE, 0, 8); \
	LOAD(op, 0, 12); \
	STORE(0); \
	rts; \
END(name)

#define MONADIC(name, op) \
FUNC(name) \
	FPSETUP; \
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

/* The running sum: set(a), add(a), get(r). */
FUNC(os_fpu_sum_set)
	FPSETUP
	LOAD(MOVE, 1, 4)
	rts
END(os_fpu_sum_set)

FUNC(os_fpu_sum_add)
	FPSETUP
	LOAD(FP882_OP_ADD, 1, 4)
	rts
END(os_fpu_sum_add)

FUNC(os_fpu_sum_get)
	FPSETUP
	STORE(1)
	rts
END(os_fpu_sum_get)

/* Loads the FPCR from d0. */
#define PRECISION \
	FPCMD	FP882_CMD_CR_IN(FP882_CR_FPCR); \
	FPWAIT; \
	move.l	%d0,OPERAND

/* a^b = e^(b ln a), with 64 bits on the way. */
FUNC(os_fpu_power)
	FPSETUP
	moveq	#FP882_FPCR_PX,%d0
	PRECISION
	LOAD(FP882_OP_LOGN, 0, 8)
	LOAD(FP882_OP_MUL, 0, 12)
	FPCMD	FP882_CMD_RR(FP882_OP_ETOX, 0, 0)
	FPWAIT
	STORE(0)
	move.l	#FP882_FPCR_DEFAULT,%d0
	PRECISION
	rts
END(os_fpu_power)
