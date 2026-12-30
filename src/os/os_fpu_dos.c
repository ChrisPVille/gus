/* os_fpu_dos.c -- the driver for an 8087, 80287 or 80387 (LT-6): its
 * instructions, and whether there is one. What is done with them is in
 * os_x87.h.
 *
 * Each instruction is a function that the compiler puts in place, marked
 * "float": compiled with -fpi87, as in the Makefile, it is the instruction with
 * the WAIT that the 8087 needs. tests/unit/t_fpu.c includes this file and is
 * compiled with -fpi: there it becomes a call of Open Watcom's emulator. */
#include "gus.h"
#include "gusos.h"
#include "gusform.h"

/* ================= instructions ================= */

#define IN_PLACE modify exact [8087]
#define MEM parm [es bx] modify exact [8087]

/* Load, add ... store and pop at an address. */
extern void ld_d(const void __far *p);
#pragma aux ld_d = float "fld qword ptr es:[bx]" MEM;
extern void ld_t(const void __far *p);
#pragma aux ld_t = float "fld tbyte ptr es:[bx]" MEM;
extern void ld_i(const void __far *p);
#pragma aux ld_i = float "fild dword ptr es:[bx]" MEM;
extern void add_d(const void __far *p);
#pragma aux add_d = float "fadd qword ptr es:[bx]" MEM;
extern void sub_d(const void __far *p);
#pragma aux sub_d = float "fsub qword ptr es:[bx]" MEM;
extern void mul_d(const void __far *p);
#pragma aux mul_d = float "fmul qword ptr es:[bx]" MEM;
extern void div_d(const void __far *p);
#pragma aux div_d = float "fdiv qword ptr es:[bx]" MEM;
/* The WAIT: the chip has written it when the function ends. */
extern void st_d(void __far *p);
#pragma aux st_d = float "fstp qword ptr es:[bx]" float "fwait" MEM;
extern void st_s(void __far *p);
#pragma aux st_s = float "fstp dword ptr es:[bx]" float "fwait" MEM;
extern void st_t(void __far *p);
#pragma aux st_t = float "fstp tbyte ptr es:[bx]" float "fwait" MEM;
extern void st_i(void __far *p);
#pragma aux st_i = float "fistp dword ptr es:[bx]" float "fwait" MEM;
extern void ld_cw(const void __far *p);
#pragma aux ld_cw = float "fldcw word ptr es:[bx]" MEM;
extern void st_sw(void __far *p);
#pragma aux st_sw = float "fstsw word ptr es:[bx]" float "fwait" MEM;

/* On the stack. */
extern void f_add(void);        /* ST1 + ST0, one less; and so on */
#pragma aux f_add = float "faddp st(1),st" IN_PLACE;
extern void f_sub(void);        /* ST1 - ST0 */
#pragma aux f_sub = float "fsubp st(1),st" IN_PLACE;
extern void f_mul(void);
#pragma aux f_mul = float "fmulp st(1),st" IN_PLACE;
extern void f_div(void);        /* ST1 / ST0 */
#pragma aux f_div = float "fdivp st(1),st" IN_PLACE;
extern void f_swap(void);
#pragma aux f_swap = float "fxch st(1)" IN_PLACE;
extern void f_drop(void);
#pragma aux f_drop = float "fstp st(0)" IN_PLACE;
extern void f_dup(void);
#pragma aux f_dup = float "fld st(0)" IN_PLACE;
extern void f_over(void);       /* a copy of ST1 */
#pragma aux f_over = float "fld st(1)" IN_PLACE;
extern void f_neg(void);
#pragma aux f_neg = float "fchs" IN_PLACE;
extern void f_abs(void);
#pragma aux f_abs = float "fabs" IN_PLACE;
extern void f_sqrt(void);
#pragma aux f_sqrt = float "fsqrt" IN_PLACE;
extern void f_one(void);
#pragma aux f_one = float "fld1" IN_PLACE;
extern void f_ln2(void);
#pragma aux f_ln2 = float "fldln2" IN_PLACE;
extern void f_log2(void);       /* log10(2) */
#pragma aux f_log2 = float "fldlg2" IN_PLACE;
extern void f_scale(void);      /* ST0 * 2^ST1, |ST1| < 32768 */
#pragma aux f_scale = float "fscale" IN_PLACE;
extern void f_ptan(void);       /* ST1 / ST0 = tan ST0, 0 <= ST0 <= pi/4 */
#pragma aux f_ptan = float "fptan" IN_PLACE;
extern void f_patan(void);      /* atan(ST1 / ST0), 0 <= ST1 < ST0 */
#pragma aux f_patan = float "fpatan" IN_PLACE;
extern void f_2xm1(void);       /* 2^ST0 - 1, 0 <= ST0 <= 1/2 */
#pragma aux f_2xm1 = float "f2xm1" IN_PLACE;
extern void f_yl2x(void);       /* ST1 log2 ST0 */
#pragma aux f_yl2x = float "fyl2x" IN_PLACE;
extern void f_yl2xp1(void);     /* ST1 log2(ST0 + 1), |ST0| < 0.29 */
#pragma aux f_yl2xp1 = float "fyl2xp1" IN_PLACE;
extern void f_test(void);       /* compares ST0 with 0 */
#pragma aux f_test = float "ftst" IN_PLACE;

#include "os_x87.h"

/* ================= finding it ================= */

/* FNINIT, FNSTSW and FNSTCW, in bytes: the emulator is not to see them, and
 * there must be no WAIT, which without a chip never ends. Then some time for
 * the chip to write. */
extern void ask(u16 __far *status, u16 __far *control);
#pragma aux ask = \
    0xDB 0xE3 \
    "mov cx, 50" \
    "l1: loop l1" \
    0x26 0xDD 0x3F \
    "mov cx, 50" \
    "l2: loop l2" \
    "mov es, dx" \
    "mov bx, si" \
    0x26 0xD9 0x3F \
    "mov cx, 50" \
    "l3: loop l3" \
    parm [es bx] [dx si] modify exact [bx cx es];

static const FmArith *begin_x87(void)
{
    summing = 0;
    precision(0);
    return &x87;
}

int os_fpu_probe(void)
{
    static int known = -1;
    static u16 status, control;
    static const FmNum two = { 0x40000000UL, 0 };
    static const FmNum three = { 0x40080000UL, 0 };
    FmNum r;

    if (known >= 0)
        return known;
    known = 0;
    status = control = 0x5A5A;
    ask(&status, &control);
    if ((status & 0xFF) != 0 || (control & 0x103F) != 0x003F)
        return 0;
    begin_x87();
    u_div(&r, &two, &three);
    known = r.hi == 0x3FE55555UL && r.lo == 0x55555555UL;
    return known;
}

const FmArith *os_fpu_arith(void)
{
    return os_fpu_probe() ? &x87 : NULL;
}
