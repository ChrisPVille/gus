/* t_x87.h -- the driver for the 8087 (src/os/os_x87.h) on the chip of the PC
 * that the tests are built on. The compiler uses other registers for its own
 * arithmetic, so what one instruction leaves on the stack is there for the
 * next. */
#ifndef T_X87_H
#define T_X87_H

#define MEMORY(name, code) \
    static void name(const void *p) \
    { \
        __asm__ __volatile__(code : : "r"(p) : "memory"); \
    }
#define STACK(name, code) \
    static void name(void) \
    { \
        __asm__ __volatile__(code); \
    }
MEMORY(ld_d, "fldl (%0)")
MEMORY(ld_t, "fldt (%0)")
MEMORY(ld_i, "fildl (%0)")
MEMORY(add_d, "faddl (%0)")
MEMORY(sub_d, "fsubl (%0)")
MEMORY(mul_d, "fmull (%0)")
MEMORY(div_d, "fdivl (%0)")
MEMORY(st_d, "fstpl (%0); fwait")
MEMORY(st_s, "fstps (%0); fwait")
MEMORY(st_t, "fstpt (%0); fwait")
MEMORY(st_i, "fistpl (%0); fwait")
MEMORY(ld_cw, "fldcw (%0)")
MEMORY(st_sw, "fstsw (%0); fwait")
/* In bytes where assemblers for Unix take a - b for b - a. */
STACK(f_add, ".byte 0xDE, 0xC1")
STACK(f_sub, ".byte 0xDE, 0xE9")
STACK(f_mul, ".byte 0xDE, 0xC9")
STACK(f_div, ".byte 0xDE, 0xF9")
STACK(f_swap, "fxch")
STACK(f_drop, "fstp %st(0)")
STACK(f_dup, "fld %st(0)")
STACK(f_over, "fld %st(1)")
STACK(f_neg, "fchs")
STACK(f_abs, "fabs")
STACK(f_sqrt, "fsqrt")
STACK(f_one, "fld1")
STACK(f_ln2, "fldln2")
STACK(f_log2, "fldlg2")
STACK(f_scale, "fscale")
STACK(f_ptan, "fptan")
STACK(f_patan, "fpatan")
STACK(f_2xm1, "f2xm1")
STACK(f_yl2x, "fyl2x")
STACK(f_yl2xp1, "fyl2xp1")
STACK(f_test, "ftst")
#undef MEMORY
#undef STACK

#include "os_x87.h"

/* How many numbers the chip still holds: none but a running sum. */
static int x87_depth(void)
{
    static u16 sw;

    st_sw(&sw);
    return (8 - (sw >> 11 & 7)) & 7;
}

#endif
